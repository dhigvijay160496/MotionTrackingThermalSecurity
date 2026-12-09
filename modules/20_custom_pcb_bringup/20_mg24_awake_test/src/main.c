#include <stdint.h>
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include "sensors.h"

/* Supervised bench-only application; not the low-power production firmware. */
#define CAM_REG_PIN 8
#define CAM_SW_PIN 7
#define SERVO_REG_PIN 1
#define SERVO_SW_PIN 0
#define SERVO_PWM_PIN 2
#define TRIGGER_PIN 5
#define ACK_PIN 0
#define LED_PIN 6
#define SETTLE_MS 2000LL
#define TEST_LIMIT_MS 900000LL
#define SERVO_CENTER_US 1500U
#define SERVO_PERIOD_MS 20LL

static const struct device *const port_a = DEVICE_DT_GET(DT_NODELABEL(gpioa));
static const struct device *const port_b = DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* Find awake_debug in the NEW zephyr.map; offsets are in README.md. */
enum debug_index {
    COMMAND, CAM_STATE, SERVO_STATE, GPIO_ERROR, UPTIME_SECONDS,
    REMAINING_SECONDS, SENSOR_SEQUENCE, THERMAL_VALID, DISTANCE_VALID,
    DISTANCE_MM, LED_LEVEL, ACK_LEVEL, SERVO_FRAMES, STOP_REASON,
    DEBUG_WORDS
};
volatile uint32_t awake_debug[DEBUG_WORDS];
static int64_t test_deadline;
static int64_t cam_ready_at;
static int64_t servo_ready_at;
static int64_t last_sensor_ms;

static void record_error(int ret)
{
    if (ret < 0 && awake_debug[GPIO_ERROR] == 0) {
        awake_debug[GPIO_ERROR] = (uint32_t)ret;
    }
}

static void servo_off(void)
{
    record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 0));
    awake_debug[SERVO_STATE] = 0;
}

static void all_off(uint32_t reason)
{
    servo_off();
    record_error(gpio_pin_set(port_a, TRIGGER_PIN, 0));
    record_error(gpio_pin_set(port_a, CAM_SW_PIN, 0));
    record_error(gpio_pin_set(port_a, CAM_REG_PIN, 0));
    awake_debug[CAM_STATE] = 0;
    awake_debug[REMAINING_SECONDS] = 0;
    awake_debug[STOP_REASON] = reason;
    test_deadline = 0;
}

static void camera_start(int64_t now)
{
    record_error(gpio_pin_set(port_a, CAM_REG_PIN, 1));
    if (awake_debug[GPIO_ERROR] == 0) {
        awake_debug[CAM_STATE] = 1;
        cam_ready_at = now + SETTLE_MS;
        test_deadline = now + TEST_LIMIT_MS;
        awake_debug[STOP_REASON] = 0;
    }
}

static void update_sensor_status(int64_t now)
{
    struct sensor_snapshot sample;
    if (get_sensor_snapshot(&sample) &&
        sample.sequence != awake_debug[SENSOR_SEQUENCE]) {
        awake_debug[SENSOR_SEQUENCE] = sample.sequence;
        awake_debug[THERMAL_VALID] = sample.thermal_valid;
        awake_debug[DISTANCE_VALID] = sample.distance_valid;
        awake_debug[DISTANCE_MM] = (uint32_t)sample.distance_mm;
        last_sensor_ms = now;
    }
    if (now - last_sensor_ms > 5000) {
        awake_debug[THERMAL_VALID] = 0;
        awake_debug[DISTANCE_VALID] = 0;
    }
}

int main(void)
{
    if (!device_is_ready(port_a) || !device_is_ready(port_b)) {
        awake_debug[GPIO_ERROR] = (uint32_t)-1;
        return 0;
    }
    record_error(gpio_pin_configure(port_a, CAM_SW_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_SW_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, CAM_REG_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_REG_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, TRIGGER_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, ACK_PIN, GPIO_INPUT));
    record_error(gpio_pin_configure(port_b, SERVO_PWM_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, LED_PIN, GPIO_OUTPUT_INACTIVE));
    if (awake_debug[GPIO_ERROR] != 0) {
        all_off(3);
        return 0;
    }

    start_sensor_acquisition();
    /* Auto-start camera only. Servo is deliberately isolated until requested. */
    camera_start(k_uptime_get());
    while (1) {
        int64_t now = k_uptime_get();
        uint32_t cmd = awake_debug[COMMAND];
        if (cmd != 0) {
            awake_debug[COMMAND] = 0;
        }
        awake_debug[UPTIME_SECONDS] = (uint32_t)(now / 1000);
        update_sensor_status(now);

        if (awake_debug[GPIO_ERROR] != 0) {
            if (awake_debug[CAM_STATE] || awake_debug[SERVO_STATE]) {
                all_off(3);
            }
        } else if (cmd == 3) {
            all_off(1);
        } else if (test_deadline != 0 && now >= test_deadline) {
            all_off(2);
        } else {
            if (cmd == 1 && awake_debug[CAM_STATE] == 0) {
                camera_start(now);
            }
            if (cmd == 10) {
                servo_off();
            }
            if (awake_debug[CAM_STATE] == 1 && now >= cam_ready_at) {
                record_error(gpio_pin_set(port_a, CAM_SW_PIN, 1));
                if (awake_debug[GPIO_ERROR] == 0) {
                    awake_debug[CAM_STATE] = 5;
                }
            }
            /* Only after camera-only power verification, command 9 adds servo. */
            if (cmd == 9 && awake_debug[CAM_STATE] == 5 &&
                awake_debug[SERVO_STATE] == 0 && awake_debug[GPIO_ERROR] == 0) {
                record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 1));
                if (awake_debug[GPIO_ERROR] == 0) {
                    awake_debug[SERVO_STATE] = 2;
                    servo_ready_at = now + SETTLE_MS;
                }
            }
            if (awake_debug[SERVO_STATE] == 2 && now >= servo_ready_at) {
                record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 1));
                if (awake_debug[GPIO_ERROR] == 0) {
                    awake_debug[SERVO_STATE] = 4;
                }
            }
            if (test_deadline > now) {
                awake_debug[REMAINING_SECONDS] =
                    (uint32_t)((test_deadline - now + 999) / 1000);
            }
        }
        /* ACK is observed for diagnostics only. No trigger or ACK dependency. */
        int ack = gpio_pin_get(port_a, ACK_PIN);
        record_error(ack);
        if (ack >= 0) {
            awake_debug[ACK_LEVEL] = (uint32_t)ack;
        }
        /* Corrected active-high LED2: heartbeat, rapid blink on missing thermal data/error. */
        uint32_t half_period = (awake_debug[THERMAL_VALID] &&
                                !awake_debug[GPIO_ERROR]) ? 500U : 100U;
        uint32_t led = ((uint64_t)now / half_period) % 2U;
        record_error(gpio_pin_set(port_a, LED_PIN, led));
        awake_debug[LED_LEVEL] = led;
        if (awake_debug[GPIO_ERROR] != 0) {
            if (awake_debug[CAM_STATE] || awake_debug[SERVO_STATE]) {
                all_off(3);
            }
        }
        if (awake_debug[SERVO_STATE] == 4 && awake_debug[GPIO_ERROR] == 0) {
            int64_t frame_start = k_uptime_get();
            record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 1));
            if (awake_debug[GPIO_ERROR] == 0) {
                k_busy_wait(SERVO_CENTER_US);
            }
            record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
            awake_debug[SERVO_FRAMES]++;
            int64_t remaining = frame_start + SERVO_PERIOD_MS - k_uptime_get();
            k_msleep(remaining > 0 ? (int32_t)remaining : 1);
        } else {
            k_msleep(10);
        }
    }
}
