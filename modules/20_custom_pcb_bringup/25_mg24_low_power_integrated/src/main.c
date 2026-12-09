#include <stdint.h>
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#ifdef CONFIG_PM
#include <zephyr/pm/pm.h>
#endif
#include "sensors.h"
#include "detection.h"
#include "aim.h"
#include <string.h>

#define TEST_DURATION_MS 900000LL
#define TRIGGER_DURATION_MS 100LL
#define TRIGGER_GUARD_MS 1000LL
#define ACK_TIMEOUT_MS 240000LL
#define ACK_MIN_MS 300LL
#define ACK_MAX_MS 800LL
#define MIN_POWER_WINDOW_MS 250000LL

#define CAM_REG_PIN 8
#define CAM_SW_PIN 7
#define SERVO_REG_PIN 1
#define SERVO_SW_PIN 0
#define SERVO_PWM_PIN 2
#define SERVO_LIMIT_MS 300000LL
#define SERVO_SETTLE_MS 2000LL
#define SERVO_PERIOD_MS 20LL
/* Servo rails must be fully off this long before the camera/ESP32 rail starts,
 * so the two never overlap (ESP32 browns out when both draw together). */
#define SERVO_OFF_GAP_MS 1000LL
/* Let the AMG8833 and PCB reach thermal steady state before the empty-scene
 * background is captured (cold calibration caused a permanent warm offset). */
#define THERMAL_WARMUP_MS 60000LL
/* Background drift: 1/DRIFT_DIV of the error per 2 s frame (~2 min constant). */
#define DRIFT_DIV 64
/* Standalone startup: calibrate an empty scene, then arm automatically.
 * Command 3 disarms until the next reset or manual calibration/arm. */
#define AUTO_ARM_ON_BOOT 1
#define TRIGGER_PIN 5
#define ACK_PIN 0
#define LED_PIN 6

static const struct device *const port_a = DEVICE_DT_GET(DT_NODELABEL(gpioa));
static const struct device *const port_b = DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* Inspect these thirteen 32-bit words through pyOCD. Find trigger_debug in zephyr.map. */
/* LAST_RESULT: 0 idle, 1 pending, 2 upload acknowledged, 3 timeout, 4 cancelled. */
enum debug_index {
    REMAINING_SECONDS, POWER_STATE, POWER_COMMAND, GPIO_INIT_DONE,
    GPIO_ERROR, BRINGUP_COUNTER, TRIGGER_COUNT, ACK_COUNT,
    TRIGGER_LEVEL, ACK_LEVEL, REQUEST_PENDING, TIMEOUT_COUNT,
    LAST_RESULT, DEBUG_WORDS
};
volatile uint32_t trigger_debug[DEBUG_WORDS];

static int64_t shutdown_time;
static int64_t pulse_end;
static int64_t next_trigger_time;
static int64_t start_time;
static int64_t ack_deadline;
static bool retry_blocked;
static int64_t ack_high_since = -1;
static int64_t camera_off_at = -1000;
static int64_t servo_off_at = -1000;
static int64_t camera_reg_at;
static int64_t camera_switch_at;

/* Writable pulse request; remaining words are diagnostics. */
enum manual_index { MANUAL_PULSE, MANUAL_STAGE, MANUAL_REJECTS,
                    MANUAL_LAST_COMMAND, MANUAL_WORDS };
volatile uint32_t manual_debug[MANUAL_WORDS] = { AIM_CENTER_US, 0, 0, 0 };
static int64_t manual_stage_at;


/* Record the first GPIO error, preserving it for debugging. */
static void record_error(int ret)
{
    if (ret < 0 && trigger_debug[GPIO_ERROR] == 0) {
        trigger_debug[GPIO_ERROR] = (uint32_t)ret;
    }
}

static void camera_power_off(void)
{
    /* Remove the trigger before shutting off the camera supply. */
    record_error(gpio_pin_set(port_a, TRIGGER_PIN, 0));
    trigger_debug[TRIGGER_LEVEL] = 0;
    pulse_end = 0;
    record_error(gpio_pin_set(port_a, CAM_SW_PIN, 0));
    record_error(gpio_pin_set(port_a, CAM_REG_PIN, 0));
    if (trigger_debug[POWER_STATE] != 0) camera_off_at = k_uptime_get();
    trigger_debug[POWER_STATE] = 0;
    ack_high_since = -1;
    trigger_debug[REMAINING_SECONDS] = 0;
    trigger_debug[ACK_LEVEL] = 0;
    shutdown_time = 0;
    if (trigger_debug[REQUEST_PENDING] != 0) {
        trigger_debug[REQUEST_PENDING] = 0;
        trigger_debug[LAST_RESULT] = 4;
    }
    retry_blocked = false;
}

/* Servo control: only the main thread writes these GPIOs. */
enum servo_index {
    SERVO_STATE, SERVO_PWM_ENABLED, SERVO_PULSE_US, SERVO_PERIOD_US,
    SERVO_FRAME_COUNT, SERVO_TARGET_X, SERVO_AIM_COUNT, SERVO_CENTER_COUNT,
    SERVO_REMAINING_SECONDS, SERVO_TIMEOUT_COUNT, SERVO_WORDS
};
volatile uint32_t servo_debug[SERVO_WORDS];
static int64_t servo_deadline;
static uint32_t aim_pulse_us = AIM_CENTER_US;
static bool pwm_enabled;
static uint32_t pulse_us = AIM_CENTER_US;

static void servo_off(void)
{
    pwm_enabled = false;
    servo_debug[SERVO_PWM_ENABLED] = 0;
    record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 0));
    if (servo_debug[SERVO_STATE] != 0) servo_off_at = k_uptime_get();
    servo_debug[SERVO_STATE] = 0;
    servo_debug[SERVO_REMAINING_SECONDS] = 0;
    servo_deadline = 0;
}

static void power_off(void)
{
    camera_power_off();
    servo_off();
    manual_debug[MANUAL_STAGE] = 0;
}

static void servo_start(int64_t now)
{
    if (trigger_debug[POWER_STATE] != 0 || servo_debug[SERVO_STATE] != 0 ||
        now - camera_off_at < SERVO_OFF_GAP_MS || trigger_debug[GPIO_ERROR] != 0) {
        return;
    }
    record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 1));
    if (trigger_debug[GPIO_ERROR] == 0) {
        servo_debug[SERVO_STATE] = 2;
        servo_deadline = now + SERVO_LIMIT_MS;
    }
}

static void servo_switch_on(void)
{
    if (trigger_debug[POWER_STATE] != 0 || servo_debug[SERVO_STATE] != 2 ||
        trigger_debug[GPIO_ERROR] != 0) return;
    record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 1));
    if (trigger_debug[GPIO_ERROR] == 0) {
        servo_debug[SERVO_STATE] = 4;
    }
}

static void servo_position(uint32_t requested_us)
{
    if (servo_debug[SERVO_STATE] != 4 || trigger_debug[POWER_STATE] != 0 ||
        trigger_debug[GPIO_ERROR] != 0) {
        return;
    }
    pulse_us = aim_clamp_us(requested_us);
    servo_debug[SERVO_PULSE_US] = pulse_us;
    pwm_enabled = true;
    servo_debug[SERVO_PWM_ENABLED] = 1;
}

/* Functional software PWM: busy-wait only during the HIGH portion.
 * Sleep during LOW so the lower-priority sensor thread can run.
 * The camera control loop runs once per frame while PWM is enabled.
 * Actual period/jitter must be checked with the scope on the board. */
static void control_loop_sleep(void)
{
    if (!pwm_enabled || servo_debug[SERVO_STATE] != 4) {
        k_msleep(10);
        return;
    }
    int64_t frame_start = k_uptime_get();
    record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 1));
    if (trigger_debug[GPIO_ERROR] == 0) {
        k_busy_wait(pulse_us);
    }
    record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
    if (trigger_debug[GPIO_ERROR] != 0) {
        power_off();
        return;
    }
    servo_debug[SERVO_FRAME_COUNT]++;
    int64_t remaining = frame_start + SERVO_PERIOD_MS - k_uptime_get();
    k_msleep(remaining > 0 ? (int32_t)remaining : 1);
}

/* Boot warm-up and calibration precede automatic arming. */
#define REG_WAIT_MS 2000LL
#define BOOT_WAIT_MS 10000LL
#define BOOT_LIMIT_MS 30000LL
#define SNAPSHOT_STALE_MS 5000LL

enum auto_index {
    AUTO_MODE, AUTO_STATE, CAL_FRAMES, SAMPLE_SEQUENCE,
    THERMAL_VALID, WARM_PIXELS, PEAK_DELTA, WEIGHTED_ROW,
    WEIGHTED_COL, HORIZONTAL_X, DISTANCE_VALID, DISTANCE_MM,
    DISTANCE_NEAR, CANDIDATE, DETECT_STREAK, CLEAR_STREAK,
    EVENT_COUNT, AUTO_SUCCESS, AUTO_FAILURE, AUTO_WORDS
};
/* mode: 0 manual, 1 dry run, 2 live, 3 one manual event. state: 0 off, 1 calibrate,
 * 2 monitor, 3 camera regulator wait, 4 boot wait, 5 upload, 6 wait clear,
 * 7 servo regulator wait, 8 servo switch wait, 9 aim settle,
 * 10 unused (center settle removed), 11 servo-off gap before camera power. */
volatile uint32_t auto_debug[AUTO_WORDS];
volatile int32_t background_x4[64];
static int32_t calibration_sum[64];
static int32_t background[64];
static int64_t stage_time;
static int64_t last_sample_time;
static uint32_t last_sequence;
static uint32_t trigger_before;
static bool boot_arm_pending;
static bool boot_cal_pending;
static int32_t background_x16[64];

/* Requested values may be written by pyOCD BEFORE command 7. Only command 7
 * (or boot calibration) copies them to the active settings. The last three
 * words are diagnostic outputs; do not write them. */
enum aim_index {
    AIM_REQUEST_CENTER, AIM_REQUEST_DIRECTION, AIM_ACTIVE_CENTER,
    AIM_ACTIVE_DIRECTION, AIM_PREVIEW_US, AIM_CONFIG_WORDS
};
volatile uint32_t aim_config[AIM_CONFIG_WORDS] = {
    AIM_DEFAULT_CENTER_COL_X100, AIM_DEFAULT_COL_INCREASES_RIGHT,
    AIM_DEFAULT_CENTER_COL_X100, AIM_DEFAULT_COL_INCREASES_RIGHT, AIM_CENTER_US
};
static uint32_t active_center_col = AIM_DEFAULT_CENTER_COL_X100;
static uint32_t active_col_increases_right = AIM_DEFAULT_COL_INCREASES_RIGHT;


static void start_calibration(void)
{
    struct sensor_snapshot snapshot;
    uint32_t requested_center = aim_config[AIM_REQUEST_CENTER];
    uint32_t requested_direction = aim_config[AIM_REQUEST_DIRECTION];
    if (aim_config_valid(requested_center, requested_direction)) {
        active_center_col = requested_center;
        active_col_increases_right = requested_direction;
    }
    /* Reject invalid requests and display the actual active values. */
    aim_config[AIM_REQUEST_CENTER] = active_center_col;
    aim_config[AIM_REQUEST_DIRECTION] = active_col_increases_right;
    aim_config[AIM_ACTIVE_CENTER] = active_center_col;
    aim_config[AIM_ACTIVE_DIRECTION] = active_col_increases_right;
    aim_config[AIM_PREVIEW_US] = AIM_CENTER_US;
    memset(calibration_sum, 0, sizeof(calibration_sum));
    memset(background, 0, sizeof(background));
    memset(background_x16, 0, sizeof(background_x16));
    for (int i = 0; i < 64; i++) {
        background_x4[i] = 0;
    }
    for (int i = 0; i < AUTO_WORDS; i++) {
        auto_debug[i] = 0;
    }
    auto_debug[WEIGHTED_ROW] = (uint32_t)-1;
    auto_debug[WEIGHTED_COL] = (uint32_t)-1;
    auto_debug[DISTANCE_MM] = (uint32_t)-1;
    auto_debug[AUTO_MODE] = 1;
    auto_debug[AUTO_STATE] = 1;
    last_sample_time = k_uptime_get();
    if (get_sensor_snapshot(&snapshot)) {
        last_sequence = snapshot.sequence;
    }
}

static void enter_lockout(void)
{
    auto_debug[AUTO_STATE] = 6;
    auto_debug[DETECT_STREAK] = 0;
    auto_debug[CLEAR_STREAK] = 0;
}

/* Consume each completed frame exactly once. Never block the camera loop. */
static bool process_detection(int64_t now)
{
    struct sensor_snapshot snapshot;
    struct thermal_metrics metrics;
    if (!get_sensor_snapshot(&snapshot) || snapshot.sequence == last_sequence) {
        if (now - last_sample_time > SNAPSHOT_STALE_MS) {
            auto_debug[THERMAL_VALID] = 0;
            aim_config[AIM_PREVIEW_US] = AIM_CENTER_US;
            auto_debug[CANDIDATE] = 0;
            auto_debug[DISTANCE_VALID] = 0;
            auto_debug[DISTANCE_NEAR] = 0;
            auto_debug[DETECT_STREAK] = 0;
            auto_debug[CLEAR_STREAK] = 0;
            if (auto_debug[AUTO_STATE] == 1) {
                auto_debug[CAL_FRAMES] = 0;
                memset(calibration_sum, 0, sizeof(calibration_sum));
            }
        }
        return false;
    }
    last_sequence = snapshot.sequence;
    last_sample_time = snapshot.timestamp_ms;
    auto_debug[SAMPLE_SEQUENCE] = last_sequence;
    auto_debug[THERMAL_VALID] = snapshot.thermal_valid &&
                               now - snapshot.timestamp_ms <= SNAPSHOT_STALE_MS;
    auto_debug[DISTANCE_VALID] = snapshot.distance_valid;
    auto_debug[DISTANCE_MM] = (uint32_t)snapshot.distance_mm;
    auto_debug[DISTANCE_NEAR] = snapshot.distance_valid &&
        snapshot.distance_mm >= 100 && snapshot.distance_mm <= 1000;
    if (!auto_debug[THERMAL_VALID]) {
        aim_config[AIM_PREVIEW_US] = AIM_CENTER_US;
        auto_debug[CANDIDATE] = 0;
        auto_debug[DETECT_STREAK] = 0;
        auto_debug[CLEAR_STREAK] = 0;
        if (auto_debug[AUTO_STATE] == 1) {
            auto_debug[CAL_FRAMES] = 0;
            memset(calibration_sum, 0, sizeof(calibration_sum));
        }
        return false;
    }
    if (auto_debug[AUTO_STATE] == 1) {
        for (int i = 0; i < 64; i++) {
            calibration_sum[i] += snapshot.pixels[i];
        }
        auto_debug[CAL_FRAMES]++;
        if (auto_debug[CAL_FRAMES] == CALIBRATION_FRAMES) {
            for (int i = 0; i < 64; i++) {
                background_x16[i] = calibration_sum[i] * 16 / CALIBRATION_FRAMES;
                background[i] = (background_x16[i] + 8) / 16;
                background_x4[i] = background[i];
            }
            auto_debug[AUTO_STATE] = 2;
            /* Require a subsequent monitoring frame before live arming. */
            auto_debug[THERMAL_VALID] = 0;
        }
        return false;
    }
    thermal_metrics_calculate(snapshot.pixels, background, &metrics);
    auto_debug[WARM_PIXELS] = metrics.warm_count;
    auto_debug[PEAK_DELTA] = (uint32_t)metrics.peak_x4;
    auto_debug[WEIGHTED_ROW] = (uint32_t)metrics.row_x100;
    auto_debug[WEIGHTED_COL] = (uint32_t)metrics.col_x100;
    int32_t horizontal = aim_horizontal_from_col(metrics.col_x100,
                                                active_center_col,
                                                active_col_increases_right);
    auto_debug[HORIZONTAL_X] = (uint32_t)horizontal;
    aim_config[AIM_PREVIEW_US] = metrics.candidate ?
        aim_pulse_for_horizontal(horizontal, active_center_col,
                                 active_col_increases_right) : AIM_CENTER_US;
    auto_debug[CANDIDATE] = metrics.candidate;
    /* Track slow thermal drift only while nothing warm is detected. */
    if ((auto_debug[AUTO_STATE] == 2 || auto_debug[AUTO_STATE] == 6) &&
        metrics.clear) {
        for (int i = 0; i < 64; i++) {
            int32_t diff = snapshot.pixels[i] * 16 - background_x16[i];
            background_x16[i] += (diff + (diff > 0 ? DRIFT_DIV - 1 : -(DRIFT_DIV - 1))) /
                                 DRIFT_DIV;
            background[i] = (background_x16[i] + 8) / 16;
            background_x4[i] = background[i];
        }
    }
    if (auto_debug[AUTO_STATE] == 2) {
        if (metrics.candidate) {
            auto_debug[DETECT_STREAK]++;
        } else {
            auto_debug[DETECT_STREAK] = 0;
        }
        if (auto_debug[DETECT_STREAK] >= DETECT_FRAMES) {
            auto_debug[EVENT_COUNT]++;
            return true;
        }
    } else if (auto_debug[AUTO_STATE] == 6) {
        if (metrics.clear) {
            auto_debug[CLEAR_STREAK]++;
        } else {
            auto_debug[CLEAR_STREAK] = 0;
        }
        if (auto_debug[CLEAR_STREAK] >= CLEAR_FRAMES) {
            auto_debug[AUTO_STATE] = 2;
            auto_debug[CLEAR_STREAK] = 0;
        }
    }
    return false;
}

/* The servo is already off during capture/upload, so finishing an event only
 * has to remove camera power and lock out until the scene clears. */
static void finish_event(int64_t now, bool acknowledged)
{
    (void)now;
    if (acknowledged) {
        auto_debug[AUTO_SUCCESS]++;
    } else {
        auto_debug[AUTO_FAILURE]++;
    }
    power_off();
    if (auto_debug[AUTO_MODE] == 3) {
        auto_debug[AUTO_MODE] = 0;
        auto_debug[AUTO_STATE] = 0;
    } else {
        enter_lockout();
    }
}

/* Return a camera command to the existing hardware-verified controller. */
static uint32_t automatic_command(uint32_t command, int64_t now)
{
    bool detected;
    if (command == 3 || trigger_debug[GPIO_ERROR] != 0) {
        if (trigger_debug[GPIO_ERROR] != 0 && (auto_debug[AUTO_MODE] == 2 || auto_debug[AUTO_MODE] == 3) &&
            auto_debug[AUTO_STATE] != 2 && auto_debug[AUTO_STATE] != 6 &&
            auto_debug[AUTO_STATE] != 10 && auto_debug[AUTO_STATE] != 0) {
            auto_debug[AUTO_FAILURE]++;
        }
        boot_arm_pending = false;
        boot_cal_pending = false;
        auto_debug[AUTO_MODE] = 0;
        auto_debug[AUTO_STATE] = 0;
        return 3;
    }
    if (servo_debug[SERVO_STATE] != 0) {
        if (now >= servo_deadline) {
            servo_debug[SERVO_TIMEOUT_COUNT]++;
            if (auto_debug[AUTO_MODE] == 2 || auto_debug[AUTO_MODE] == 3) {
                auto_debug[AUTO_FAILURE]++;
            }
            auto_debug[AUTO_MODE] = 0;
            auto_debug[AUTO_STATE] = 0;
            return 3;
        }
        servo_debug[SERVO_REMAINING_SECONDS] =
            (uint32_t)((servo_deadline - now + 999) / 1000);
    }
    if (command == 7 && trigger_debug[POWER_STATE] == 0 &&
        servo_debug[SERVO_STATE] == 0 &&
        (auto_debug[AUTO_STATE] == 0 || auto_debug[AUTO_STATE] == 2 ||
         auto_debug[AUTO_STATE] == 6)) {
        boot_arm_pending = false;
        boot_cal_pending = false;
        start_calibration();
        return 0;
    }
    if (auto_debug[AUTO_MODE] == 0) {
        uint32_t stage = manual_debug[MANUAL_STAGE];
        if (command != 0) {
            boot_cal_pending = false;
            boot_arm_pending = false;
            manual_debug[MANUAL_LAST_COMMAND] = command;
        }
        if (command == 10) {
            servo_off();
            if (stage >= 1 && stage <= 3) manual_debug[MANUAL_STAGE] = 0;
            return 0;
        }
        if (command == 14) {
            camera_power_off();
            if (stage == 4) manual_debug[MANUAL_STAGE] = 0;
            return 0;
        }
        if (command == 9 || command == 11) {
            if (stage != 0 || trigger_debug[POWER_STATE] != 0 ||
                servo_debug[SERVO_STATE] != 0 || now - camera_off_at < SERVO_OFF_GAP_MS) {
                manual_debug[MANUAL_REJECTS]++;
                return 0;
            }
            aim_pulse_us = aim_clamp_us(manual_debug[MANUAL_PULSE]);
            manual_debug[MANUAL_PULSE] = aim_pulse_us;
            servo_start(now);
            if (servo_debug[SERVO_STATE] != 2) return 0;
            if (command == 11) {
                auto_debug[AUTO_MODE] = 3; /* one manual event */
                auto_debug[AUTO_STATE] = 7;
                auto_debug[EVENT_COUNT]++;
                stage_time = now;
            } else {
                manual_debug[MANUAL_STAGE] = 1;
                manual_stage_at = now;
            }
            return 0;
        }
        if (command == 12) {
            if (stage == 3 && servo_debug[SERVO_STATE] == 4) {
                manual_debug[MANUAL_PULSE] = aim_clamp_us(manual_debug[MANUAL_PULSE]);
                servo_position(manual_debug[MANUAL_PULSE]);
            } else manual_debug[MANUAL_REJECTS]++;
            return 0;
        }
        if (command == 13) {
            if (stage != 0 || servo_debug[SERVO_STATE] != 0 ||
                trigger_debug[POWER_STATE] != 0 || now - servo_off_at < SERVO_OFF_GAP_MS) {
                manual_debug[MANUAL_REJECTS]++;
                return 0;
            }
            manual_debug[MANUAL_STAGE] = 4;
            manual_stage_at = now;
            return 1; /* camera regulator, followed by switch below */
        }
        if (stage == 1 && now - manual_stage_at >= REG_WAIT_MS) {
            servo_switch_on();
            manual_debug[MANUAL_STAGE] = 2;
            manual_stage_at = now;
        } else if (stage == 2 && now - manual_stage_at >= REG_WAIT_MS) {
            servo_position(aim_pulse_us);
            manual_debug[MANUAL_STAGE] = 3;
        } else if (stage == 4 && now - manual_stage_at >= REG_WAIT_MS) {
            manual_debug[MANUAL_STAGE] = 0;
            return 5;
        }
        if (command == 1 || command == 5 || command == 6) return command;
        if (command != 0) manual_debug[MANUAL_REJECTS]++;
        return 0;
    }
    /* During automatic operation only cancel, or idle calibration/arming, is accepted. */
    if (command != 0 && command != 8) manual_debug[MANUAL_REJECTS]++;
    detected = auto_debug[AUTO_MODE] == 3 ? false : process_detection(now);
    if ((command == 8 || boot_arm_pending) && auto_debug[AUTO_MODE] == 1 &&
        auto_debug[AUTO_STATE] == 2 && auto_debug[THERMAL_VALID] &&
        !auto_debug[CANDIDATE] && !detected &&
        trigger_debug[POWER_STATE] == 0 && servo_debug[SERVO_STATE] == 0) {
        auto_debug[AUTO_MODE] = 2;
        boot_arm_pending = false;
    }
    if (detected) {
        if (auto_debug[AUTO_MODE] == 1) {
            enter_lockout();
            return 0;
        }
        /* Freeze the event's target; later sensor frames do not move the camera. */
        int32_t horizontal = (int32_t)auto_debug[HORIZONTAL_X];
        servo_debug[SERVO_TARGET_X] = (uint32_t)horizontal;
        aim_pulse_us = aim_pulse_for_horizontal(horizontal, active_center_col,
                                              active_col_increases_right);
        servo_start(now);
        stage_time = now;
        auto_debug[AUTO_STATE] = 7;
        return 0;
    }
    if (auto_debug[AUTO_STATE] == 7) {
        if (servo_debug[SERVO_STATE] != 2) {
            finish_event(now, false);
        } else if (now - stage_time >= REG_WAIT_MS) {
            servo_switch_on();
            stage_time = now;
            auto_debug[AUTO_STATE] = 8;
        }
    } else if (auto_debug[AUTO_STATE] == 8) {
        if (servo_debug[SERVO_STATE] != 4) {
            finish_event(now, false);
        } else if (now - stage_time >= REG_WAIT_MS) {
            servo_position(aim_pulse_us);
            stage_time = now;
            auto_debug[AUTO_STATE] = 9;
        }
    } else if (auto_debug[AUTO_STATE] == 9) {
        if (!pwm_enabled || servo_debug[SERVO_STATE] != 4) {
            finish_event(now, false);
        } else if (now - stage_time >= SERVO_SETTLE_MS) {
            servo_debug[SERVO_AIM_COUNT]++;
            /* Servo job done: remove ALL servo power before the ESP32 starts.
             * No holding torque afterwards; the camera keeps the last angle. */
            servo_off();
            stage_time = now;
            auto_debug[AUTO_STATE] = 11;
        }
    } else if (auto_debug[AUTO_STATE] == 11) {
        if (servo_debug[SERVO_STATE] != 0 || pwm_enabled) {
            finish_event(now, false);
        } else if (now - stage_time >= SERVO_OFF_GAP_MS) {
            stage_time = now;
            auto_debug[AUTO_STATE] = 3;
            return 1;
        }
    } else if (auto_debug[AUTO_STATE] == 3) {
        if (trigger_debug[POWER_STATE] != 1) {
            finish_event(now, false);
        } else if (now - stage_time >= REG_WAIT_MS) {
            stage_time = now;
            auto_debug[AUTO_STATE] = 4;
            return 5;
        }
    } else if (auto_debug[AUTO_STATE] == 4) {
        if (trigger_debug[POWER_STATE] != 5 || now - stage_time >= BOOT_LIMIT_MS) {
            finish_event(now, false);
        } else if (now - stage_time >= BOOT_WAIT_MS && trigger_debug[ACK_LEVEL] == 0 &&
            trigger_debug[TRIGGER_LEVEL] == 0 && now >= next_trigger_time &&
            !retry_blocked && shutdown_time - now >= MIN_POWER_WINDOW_MS) {
            trigger_before = trigger_debug[TRIGGER_COUNT];
            auto_debug[AUTO_STATE] = 5;
            return 6;
        }
    } else if (auto_debug[AUTO_STATE] == 5) {
        if (trigger_debug[TRIGGER_COUNT] == trigger_before ||
            trigger_debug[REQUEST_PENDING] == 0) {
            bool acknowledged = trigger_debug[TRIGGER_COUNT] != trigger_before &&
                                trigger_debug[LAST_RESULT] == 2;
            finish_event(now, acknowledged);
        }
    }
    return 0;
}

/* PM diagnostics are requests/notifications, not a direct hardware EM trace.
 * Only the LED enable word is intended to be written by the debugger. */
enum pm_debug_index {
    PM_REQUEST_COUNT, PM_RESUME_COUNT, PM_OTHER_STATE_COUNT,
    PM_STANDBY_WAIT_COUNT, PM_LED_ENABLE, PM_LAST_WAIT_MS, PM_WORDS
};
volatile uint32_t pm_debug[PM_WORDS] = {0, 0, 0, 0, 1, 0};

#ifdef CONFIG_PM
static void sleep_entry(enum pm_state state)
{
    if (state == PM_STATE_SUSPEND_TO_IDLE) {
        pm_debug[PM_REQUEST_COUNT]++;
    } else {
        pm_debug[PM_OTHER_STATE_COUNT]++;
    }
}

static void sleep_exit(enum pm_state state)
{
    if (state == PM_STATE_SUSPEND_TO_IDLE) {
        pm_debug[PM_RESUME_COUNT]++;
    }
}

static struct pm_notifier sleep_notifier = {
    .state_entry = sleep_entry,
    .state_exit = sleep_exit,
};
#endif

/* No high-power domain is on. Preserve a bounded SWD command response time,
 * wake immediately on new sensor data, and honor the armed LED pulse edges. */
static int32_t standby_wait_ms(int64_t now)
{
    uint32_t mode = auto_debug[AUTO_MODE];
    uint32_t state = auto_debug[AUTO_STATE];
    if (trigger_debug[GPIO_ERROR] != 0 || boot_cal_pending || state == 1 ||
        state == 6 || (mode == 1 && state == 2)) {
        return 50; /* preserve visible diagnostic patterns */
    }
    if (mode == 2 && state == 2 && pm_debug[PM_LED_ENABLE] != 0) {
        int32_t phase = (int32_t)(now % 2000);
        int32_t to_edge = phase < 50 ? 50 - phase : 2000 - phase;
        return to_edge < 500 ? to_edge : 500;
    }
    return 500; /* service debugger writes even if no new sample arrives */
}

static void wait_for_next_control(int64_t now)
{
    uint32_t state = auto_debug[AUTO_STATE];
    if (trigger_debug[POWER_STATE] != 0 || servo_debug[SERVO_STATE] != 0 ||
        manual_debug[MANUAL_STAGE] != 0 || pwm_enabled ||
        (state != 0 && state != 1 && state != 2 && state != 6)) {
        /* Keep existing PWM/trigger/ACK timing while an event runs. */
        control_loop_sleep();
        return;
    }
    int32_t delay = standby_wait_ms(now);
    pm_debug[PM_STANDBY_WAIT_COUNT]++;
    pm_debug[PM_LAST_WAIT_MS] = (uint32_t)delay;
#ifdef CONFIG_PM
    wait_for_sensor_update(delay);
#else
    k_msleep(delay); /* host-only test harness */
#endif
}

/* LED2 (PA6, active high) status. Patterns:
 *  warm-up          2 Hz blink          calibrating     5 Hz blink
 *  dry-run waiting  1 Hz blink          armed (live)    short flash every 2 s
 *  lockout          double flash / 1 s  event running   solid ON
 *  GPIO error       10 Hz blink         manual power on solid ON */
static void led_update(int64_t now)
{
    static int led_level = -1;
    uint32_t mode = auto_debug[AUTO_MODE];
    uint32_t st = auto_debug[AUTO_STATE];
    int level;
    if (trigger_debug[GPIO_ERROR] != 0) {
        level = (now / 50) % 2;
    } else if (boot_cal_pending) {
        level = (now / 250) % 2;
    } else if (st == 1) {
        level = (now / 100) % 2;
    } else if (st == 6) {
        int64_t p = now % 1000;
        level = (p < 100) || (p >= 200 && p < 300);
    } else if (mode == 2 && st == 2) {
        level = pm_debug[PM_LED_ENABLE] != 0 && (now % 2000) < 50;
    } else if (mode == 1 && st == 2) {
        level = (now / 500) % 2;
    } else if (st != 0 || trigger_debug[POWER_STATE] != 0 ||
               servo_debug[SERVO_STATE] != 0) {
        level = 1;
    } else {
        level = 0;
    }
    if (level != led_level) {
        led_level = level;
        (void)gpio_pin_set(port_a, LED_PIN, level);
    }
}

int main(void)
{
    int ret;
    int ack;
    int64_t now;
    uint32_t command;

    if (!device_is_ready(port_a) || !device_is_ready(port_b)) {
        trigger_debug[GPIO_ERROR] = (uint32_t)-1;
        return 0;
    }

    /* Disable load switches first, then regulators and trigger. */
    record_error(gpio_pin_configure(port_a, CAM_SW_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_SW_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, CAM_REG_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_REG_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, TRIGGER_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, LED_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, ACK_PIN, GPIO_INPUT));
    record_error(gpio_pin_configure(port_b, SERVO_PWM_PIN, GPIO_OUTPUT_INACTIVE));

    if (trigger_debug[GPIO_ERROR] != 0) {
        power_off();
        return 0;
    }

    servo_debug[SERVO_PULSE_US] = AIM_CENTER_US;
    servo_debug[SERVO_PERIOD_US] = 20000U;
    trigger_debug[GPIO_INIT_DONE] = 1;
    start_time = k_uptime_get();

#ifdef CONFIG_PM
    pm_notifier_register(&sleep_notifier);
#endif

    /* Lower-priority sensor thread; independent of the main control loop. */
    start_sensor_acquisition();
    if (AUTO_ARM_ON_BOOT) {
        /* Calibration starts after THERMAL_WARMUP_MS, then arms automatically. */
        boot_cal_pending = true;
    }

    while (1) {
        now = k_uptime_get();
        trigger_debug[BRINGUP_COUNTER] = (uint32_t)((now - start_time) / 1000);

        /* The actual shutdown deadline is independent of the displayed count. */
        if (trigger_debug[POWER_STATE] != 0) {
            if (now >= shutdown_time) {
                camera_power_off();
            } else {
                trigger_debug[REMAINING_SECONDS] =
                    (uint32_t)((shutdown_time - now + 999) / 1000);
            }
        }

        if (trigger_debug[TRIGGER_LEVEL] != 0 && now >= pulse_end) {
            ret = gpio_pin_set(port_a, TRIGGER_PIN, 0);
            record_error(ret);
            trigger_debug[TRIGGER_LEVEL] = 0;
        }

        /* Success requires a complete nominal 500 ms ACK, not a brief edge. */
        if (trigger_debug[POWER_STATE] == 5) {
            ack = gpio_pin_get(port_a, ACK_PIN);
            if (ack < 0) {
                record_error(ack);
            } else {
                if (trigger_debug[REQUEST_PENDING] != 0 && now < ack_deadline) {
                    if (ack == 1 && trigger_debug[ACK_LEVEL] == 0 && now >= pulse_end) {
                        ack_high_since = now;
                    } else if (ack == 0 && trigger_debug[ACK_LEVEL] == 1) {
                        int64_t width = now - ack_high_since;
                        if (ack_high_since >= 0 && width >= ACK_MIN_MS && width <= ACK_MAX_MS) {
                            trigger_debug[ACK_COUNT]++;
                            trigger_debug[REQUEST_PENDING] = 0;
                            trigger_debug[LAST_RESULT] = 2;
                        }
                        ack_high_since = -1;
                    }
                    if (ack_high_since >= 0 && now - ack_high_since > ACK_MAX_MS) {
                        ack_high_since = -1;
                    }
                }
                trigger_debug[ACK_LEVEL] = (uint32_t)ack;
            }
        }

        if (trigger_debug[REQUEST_PENDING] != 0 && now >= ack_deadline) {
            trigger_debug[REQUEST_PENDING] = 0;
            ack_high_since = -1;
            trigger_debug[TIMEOUT_COUNT]++;
            trigger_debug[LAST_RESULT] = 3;
            /* A late ACK must not be attributed to a later request. Power-cycle first. */
            retry_blocked = true;
        }

        command = trigger_debug[POWER_COMMAND];
        if (command != 0) {
            trigger_debug[POWER_COMMAND] = 0;
        }

        if (command != 0 && auto_debug[AUTO_MODE] == 0) boot_cal_pending = false;
        if (boot_cal_pending && now - start_time >= THERMAL_WARMUP_MS &&
            auto_debug[AUTO_MODE] == 0 && trigger_debug[POWER_STATE] == 0 &&
            servo_debug[SERVO_STATE] == 0) {
            boot_cal_pending = false;
            start_calibration();
            boot_arm_pending = true;
        }
        command = automatic_command(command, now);

        if (command == 3) {
            power_off();
        } else if (trigger_debug[GPIO_ERROR] == 0) {
            if (command == 1 && trigger_debug[POWER_STATE] == 0 &&
                servo_debug[SERVO_STATE] == 0 && !pwm_enabled &&
                now - servo_off_at >= SERVO_OFF_GAP_MS) {
                ret = gpio_pin_set(port_a, CAM_REG_PIN, 1);
                record_error(ret);
                if (ret == 0) {
                    trigger_debug[POWER_STATE] = 1;
                    camera_reg_at = now;
                    shutdown_time = now + TEST_DURATION_MS;
                }
            } else if (command == 5 && trigger_debug[POWER_STATE] == 1 &&
                       servo_debug[SERVO_STATE] == 0 && now - camera_reg_at >= REG_WAIT_MS) {
                ret = gpio_pin_set(port_a, CAM_SW_PIN, 1);
                record_error(ret);
                if (ret == 0) {
                    trigger_debug[POWER_STATE] = 5;
                    camera_switch_at = now;
                    shutdown_time = now + TEST_DURATION_MS;
                }
            } else if (command == 6 && trigger_debug[POWER_STATE] == 5 &&
                       servo_debug[SERVO_STATE] == 0 && now - camera_switch_at >= BOOT_WAIT_MS &&
                       trigger_debug[TRIGGER_LEVEL] == 0 &&
                       trigger_debug[ACK_LEVEL] == 0 && now >= next_trigger_time &&
                       trigger_debug[REQUEST_PENDING] == 0 && !retry_blocked &&
                       shutdown_time - now >= MIN_POWER_WINDOW_MS) {
                ret = gpio_pin_set(port_a, TRIGGER_PIN, 1);
                record_error(ret);
                if (ret == 0) {
                    trigger_debug[TRIGGER_LEVEL] = 1;
                    trigger_debug[TRIGGER_COUNT]++;
                    pulse_end = now + TRIGGER_DURATION_MS;
                    next_trigger_time = now + TRIGGER_GUARD_MS;
                    ack_deadline = now + ACK_TIMEOUT_MS;
                    ack_high_since = -1;
                    trigger_debug[REQUEST_PENDING] = 1;
                    trigger_debug[LAST_RESULT] = 1;
                }
            } else if (command != 0) {
                manual_debug[MANUAL_REJECTS]++;
            }
        }

        /* Do not leave a switched domain enabled after a GPIO error. */
        if (trigger_debug[GPIO_ERROR] != 0 &&
            (trigger_debug[POWER_STATE] != 0 || servo_debug[SERVO_STATE] != 0)) {
            power_off();
        }

        led_update(now);
        wait_for_next_control(now);
    }
}
