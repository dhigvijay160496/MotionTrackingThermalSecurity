#include <stdint.h>
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include "sensors.h"
#include "detection.h"
#include <string.h>

#define TEST_DURATION_MS 900000LL
#define TRIGGER_DURATION_MS 100LL
#define TRIGGER_GUARD_MS 1000LL
#define ACK_TIMEOUT_MS 240000LL
#define MIN_POWER_WINDOW_MS 250000LL

#define CAM_REG_PIN 8
#define CAM_SW_PIN 7
#define SERVO_REG_PIN 1
#define SERVO_SW_PIN 0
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

/* Record the first GPIO error, preserving it for debugging. */
static void record_error(int ret)
{
    if (ret < 0 && trigger_debug[GPIO_ERROR] == 0) {
        trigger_debug[GPIO_ERROR] = (uint32_t)ret;
    }
}

static void power_off(void)
{
    /* Remove the trigger before shutting off the camera supply. */
    record_error(gpio_pin_set(port_a, TRIGGER_PIN, 0));
    trigger_debug[TRIGGER_LEVEL] = 0;
    pulse_end = 0;
    record_error(gpio_pin_set(port_a, CAM_SW_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 0));
    record_error(gpio_pin_set(port_a, CAM_REG_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 0));
    trigger_debug[POWER_STATE] = 0;
    trigger_debug[REMAINING_SECONDS] = 0;
    trigger_debug[ACK_LEVEL] = 0;
    shutdown_time = 0;
    if (trigger_debug[REQUEST_PENDING] != 0) {
        trigger_debug[REQUEST_PENDING] = 0;
        trigger_debug[LAST_RESULT] = 4;
    }
    retry_blocked = false;
}

/* Automatic mode is intentionally disabled at reset. */
#define REG_WAIT_MS 2000LL
#define BOOT_WAIT_MS 10000LL
#define BOOT_LIMIT_MS 15000LL
#define SNAPSHOT_STALE_MS 5000LL
#define CENTER_ROW_X100 270

enum auto_index {
    AUTO_MODE, AUTO_STATE, CAL_FRAMES, SAMPLE_SEQUENCE,
    THERMAL_VALID, WARM_PIXELS, PEAK_DELTA, WEIGHTED_ROW,
    WEIGHTED_COL, HORIZONTAL_X, DISTANCE_VALID, DISTANCE_MM,
    DISTANCE_NEAR, CANDIDATE, DETECT_STREAK, CLEAR_STREAK,
    EVENT_COUNT, AUTO_SUCCESS, AUTO_FAILURE, AUTO_WORDS
};
/* mode: 0 manual, 1 dry run, 2 live. state: 0 off, 1 calibrate,
 * 2 monitor, 3 regulator wait, 4 boot wait, 5 upload, 6 wait for clear. */
volatile uint32_t auto_debug[AUTO_WORDS];
volatile int32_t background_x4[64];
static int32_t calibration_sum[64];
static int32_t background[64];
static int64_t stage_time;
static int64_t last_sample_time;
static uint32_t last_sequence;
static uint32_t trigger_before;

static void start_calibration(void)
{
    struct sensor_snapshot snapshot;
    memset(calibration_sum, 0, sizeof(calibration_sum));
    memset(background, 0, sizeof(background));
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
                background[i] = calibration_sum[i] / CALIBRATION_FRAMES;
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
    auto_debug[HORIZONTAL_X] = metrics.row_x100 >= 0 ?
        (uint32_t)(CENTER_ROW_X100 - metrics.row_x100) : 0;
    auto_debug[CANDIDATE] = metrics.candidate;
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

/* Return a command for the existing, hardware-verified power-control code.
 * Only the main thread writes camera GPIOs. */
static uint32_t automatic_command(uint32_t command, int64_t now)
{
    bool detected;
    if (command == 3) {
        auto_debug[AUTO_MODE] = 0;
        auto_debug[AUTO_STATE] = 0;
        return 3;
    }
    if (trigger_debug[GPIO_ERROR] != 0) {
        auto_debug[AUTO_MODE] = 0;
        auto_debug[AUTO_STATE] = 0;
        return 3;
    }
    if (command == 7 && trigger_debug[POWER_STATE] == 0) {
        start_calibration();
        return 0;
    }
    if (auto_debug[AUTO_MODE] == 0) {
        return command;
    }
    detected = process_detection(now);
    if (command == 8 && auto_debug[AUTO_MODE] == 1 &&
        auto_debug[AUTO_STATE] == 2 && auto_debug[THERMAL_VALID] &&
        !auto_debug[CANDIDATE] && !detected &&
        trigger_debug[POWER_STATE] == 0) {
        auto_debug[AUTO_MODE] = 2;
    }
    if (detected) {
        if (auto_debug[AUTO_MODE] == 1) {
            enter_lockout();
            return 0;
        }
        stage_time = now;
        auto_debug[AUTO_STATE] = 3;
        return 1;
    }
    if (auto_debug[AUTO_STATE] == 3) {
        if (trigger_debug[POWER_STATE] != 1) {
            auto_debug[AUTO_FAILURE]++;
            enter_lockout();
            return 3;
        }
        if (now - stage_time >= REG_WAIT_MS) {
            stage_time = now;
            auto_debug[AUTO_STATE] = 4;
            return 5;
        }
    } else if (auto_debug[AUTO_STATE] == 4) {
        if (trigger_debug[POWER_STATE] != 5 || now - stage_time >= BOOT_LIMIT_MS) {
            auto_debug[AUTO_FAILURE]++;
            enter_lockout();
            return 3;
        }
        if (now - stage_time >= BOOT_WAIT_MS && trigger_debug[ACK_LEVEL] == 0 &&
            trigger_debug[TRIGGER_LEVEL] == 0 && now >= next_trigger_time &&
            !retry_blocked && shutdown_time - now >= MIN_POWER_WINDOW_MS) {
            trigger_before = trigger_debug[TRIGGER_COUNT];
            auto_debug[AUTO_STATE] = 5;
            return 6;
        }
    } else if (auto_debug[AUTO_STATE] == 5) {
        if (trigger_debug[TRIGGER_COUNT] == trigger_before ||
            trigger_debug[REQUEST_PENDING] == 0) {
            if (trigger_debug[TRIGGER_COUNT] != trigger_before &&
                trigger_debug[LAST_RESULT] == 2) {
                auto_debug[AUTO_SUCCESS]++;
            } else {
                auto_debug[AUTO_FAILURE]++;
            }
            enter_lockout();
            return 3;
        }
    }
    /* Ignore manual power commands while auto mode is active. */
    return 0;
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

    if (trigger_debug[GPIO_ERROR] != 0) {
        return 0;
    }

    trigger_debug[GPIO_INIT_DONE] = 1;
    start_time = k_uptime_get();

    /* Lower-priority sensor thread; keep the 10 ms camera loop independent. */
    start_sensor_acquisition();

    while (1) {
        now = k_uptime_get();
        trigger_debug[BRINGUP_COUNTER] = (uint32_t)((now - start_time) / 1000);

        /* The actual shutdown deadline is independent of the displayed count. */
        if (trigger_debug[POWER_STATE] != 0) {
            if (now >= shutdown_time) {
                power_off();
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

        /* Accept one rising edge per outstanding request; ignore startup transitions. */
        if (trigger_debug[POWER_STATE] == 5) {
            ack = gpio_pin_get(port_a, ACK_PIN);
            if (ack < 0) {
                record_error(ack);
            } else {
                if (ack == 1 && trigger_debug[ACK_LEVEL] == 0 &&
                    trigger_debug[REQUEST_PENDING] != 0 &&
                    now < ack_deadline && now >= pulse_end) {
                    trigger_debug[ACK_COUNT]++;
                    trigger_debug[REQUEST_PENDING] = 0;
                    trigger_debug[LAST_RESULT] = 2;
                }
                trigger_debug[ACK_LEVEL] = (uint32_t)ack;
            }
        }

        if (trigger_debug[REQUEST_PENDING] != 0 && now >= ack_deadline) {
            trigger_debug[REQUEST_PENDING] = 0;
            trigger_debug[TIMEOUT_COUNT]++;
            trigger_debug[LAST_RESULT] = 3;
            /* A late ACK must not be attributed to a later request. Power-cycle first. */
            retry_blocked = true;
        }

        command = trigger_debug[POWER_COMMAND];
        if (command != 0) {
            trigger_debug[POWER_COMMAND] = 0;
        }

        command = automatic_command(command, now);

        if (command == 3) {
            power_off();
        } else if (trigger_debug[GPIO_ERROR] == 0) {
            if (command == 1 && trigger_debug[POWER_STATE] == 0) {
                ret = gpio_pin_set(port_a, CAM_REG_PIN, 1);
                record_error(ret);
                if (ret == 0) {
                    trigger_debug[POWER_STATE] = 1;
                    shutdown_time = now + TEST_DURATION_MS;
                }
            } else if (command == 5 && trigger_debug[POWER_STATE] == 1) {
                ret = gpio_pin_set(port_a, CAM_SW_PIN, 1);
                record_error(ret);
                if (ret == 0) {
                    trigger_debug[POWER_STATE] = 5;
                    shutdown_time = now + TEST_DURATION_MS;
                }
            } else if (command == 6 && trigger_debug[POWER_STATE] == 5 &&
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
                    trigger_debug[REQUEST_PENDING] = 1;
                    trigger_debug[LAST_RESULT] = 1;
                }
            }
        }

        /* Do not leave a switched domain enabled after a GPIO error. */
        if (trigger_debug[GPIO_ERROR] != 0 && trigger_debug[POWER_STATE] != 0) {
            power_off();
        }

        k_msleep(10);
    }
}
