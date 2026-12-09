#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>

#define CAM_REG_PIN 8
#define CAM_SW_PIN 7
#define CAM_TRIGGER_PIN 5
#define LED_PIN 6
#define SERVO_REG_PIN 1
#define SERVO_SW_PIN 0
#define SERVO_PWM_PIN 2
#define POWER_TIMEOUT_MS 60000LL
#define PWM_PERIOD_US 20000U
#define PWM_CENTER_US 1500U

static const struct device *const port_a = DEVICE_DT_GET(DT_NODELABEL(gpioa));
static const struct device *const port_b = DEVICE_DT_GET(DT_NODELABEL(gpiob));

enum debug_index {
    COMMAND, STATE, INIT_DONE, GPIO_ERROR, REMAINING_SECONDS,
    PWM_ENABLED, PULSE_US, PERIOD_US, FRAME_COUNT, WORDS
};
volatile uint32_t servo_debug[WORDS];
static int64_t deadline;
static int64_t reg_ready_at;
static int64_t switch_ready_at;

static void record_error(int ret)
{
    if (ret < 0 && servo_debug[GPIO_ERROR] == 0) {
        servo_debug[GPIO_ERROR] = (uint32_t)ret;
    }
}

static void power_off(void)
{
    servo_debug[PWM_ENABLED] = 0;
    record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 0));
    record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 0));
    servo_debug[STATE] = 0;
    servo_debug[REMAINING_SECONDS] = 0;
    deadline = 0;
}

int main(void)
{
    uint32_t command;
    int64_t now;

    if (!device_is_ready(port_a) || !device_is_ready(port_b)) {
        servo_debug[GPIO_ERROR] = (uint32_t)-1;
        return 0;
    }

    /* Disable both power domains and hold signal pins low. */
    record_error(gpio_pin_configure(port_a, CAM_SW_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_SW_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, CAM_REG_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_REG_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, CAM_TRIGGER_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_a, LED_PIN, GPIO_OUTPUT_INACTIVE));
    record_error(gpio_pin_configure(port_b, SERVO_PWM_PIN, GPIO_OUTPUT_INACTIVE));

    if (servo_debug[GPIO_ERROR] != 0) {
        power_off();
        return 0;
    }

    servo_debug[PULSE_US] = PWM_CENTER_US;
    servo_debug[PERIOD_US] = PWM_PERIOD_US;
    servo_debug[INIT_DONE] = 1;

    while (1) {
        now = k_uptime_get();
        if (servo_debug[STATE] != 0) {
            if (now >= deadline) {
                power_off();
            } else {
                servo_debug[REMAINING_SECONDS] = (uint32_t)((deadline - now + 999) / 1000);
            }
        }

        command = servo_debug[COMMAND];
        if (command != 0) {
            servo_debug[COMMAND] = 0;
        }

        if (command == 3) {
            power_off();
        } else if (servo_debug[GPIO_ERROR] == 0) {
            if (command == 2 && servo_debug[STATE] == 0) {
                record_error(gpio_pin_set(port_b, SERVO_REG_PIN, 1));
                if (servo_debug[GPIO_ERROR] == 0) {
                    servo_debug[STATE] = 2;
                    reg_ready_at = now + 2000;
                    deadline = now + POWER_TIMEOUT_MS;
                }
            } else if (command == 4 && servo_debug[STATE] == 2 && now >= reg_ready_at) {
                record_error(gpio_pin_set(port_b, SERVO_SW_PIN, 1));
                if (servo_debug[GPIO_ERROR] == 0) {
                    servo_debug[STATE] = 4;
                    switch_ready_at = now + 2000;
                    deadline = now + POWER_TIMEOUT_MS;
                }
            } else if (command == 5 && servo_debug[STATE] == 4 && now >= switch_ready_at) {
                servo_debug[PULSE_US] = PWM_CENTER_US;
                servo_debug[PWM_ENABLED] = 1;
                deadline = now + POWER_TIMEOUT_MS;
            } else if (command == 7 && servo_debug[STATE] == 4 &&
                       servo_debug[PWM_ENABLED] != 0) {
                servo_debug[PULSE_US] = 1300U;
            } else if (command == 8 && servo_debug[STATE] == 4 &&
                       servo_debug[PWM_ENABLED] != 0) {
                servo_debug[PULSE_US] = 1700U;
            } else if (command == 6) {
                servo_debug[PWM_ENABLED] = 0;
                record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
            }
        }

        if (servo_debug[GPIO_ERROR] != 0) {
            power_off();
        }

        /* Temporary scope-test PWM only. Busy waits avoid RTOS tick rounding.
         * GPIO overhead and interrupts add timing error; measure on hardware.
         * Final integrated app should use a hardware PWM peripheral. */
        if (servo_debug[STATE] == 4 && servo_debug[PWM_ENABLED] != 0) {
            uint32_t pulse_us = servo_debug[PULSE_US];

            /* Restrict this initial movement test to a narrow range. */
            if (pulse_us < 1300U || pulse_us > 1700U) {
                pulse_us = PWM_CENTER_US;
                servo_debug[PULSE_US] = PWM_CENTER_US;
            }

            record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 1));
            k_busy_wait(pulse_us);
            record_error(gpio_pin_set(port_b, SERVO_PWM_PIN, 0));
            k_busy_wait(PWM_PERIOD_US - pulse_us);
            servo_debug[FRAME_COUNT]++;
        } else {
            k_msleep(10);
        }
    }
}
