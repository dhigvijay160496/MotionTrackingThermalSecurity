#include <stdint.h>
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>

#define TEST_DURATION_MS 900000LL
#define TRIGGER_DURATION_MS 100LL
#define TRIGGER_GUARD_MS 1000LL

#define CAM_REG_PIN 8
#define CAM_SW_PIN 7
#define SERVO_REG_PIN 1
#define SERVO_SW_PIN 0
#define TRIGGER_PIN 5
#define ACK_PIN 0
#define LED_PIN 6

static const struct device *const port_a = DEVICE_DT_GET(DT_NODELABEL(gpioa));
static const struct device *const port_b = DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* Inspect these ten 32-bit words through pyOCD. Find the symbol in zephyr.map. */
enum debug_index {
    REMAINING_SECONDS, POWER_STATE, POWER_COMMAND, GPIO_INIT_DONE,
    GPIO_ERROR, BRINGUP_COUNTER, TRIGGER_COUNT, ACK_COUNT,
    TRIGGER_LEVEL, ACK_LEVEL, DEBUG_WORDS
};
volatile uint32_t trigger_debug[DEBUG_WORDS];

static int64_t shutdown_time;
static int64_t pulse_end;
static int64_t next_trigger_time;
static int64_t start_time;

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

        /* Count rising ACK edges only when the camera rail is enabled. */
        if (trigger_debug[POWER_STATE] == 5) {
            ack = gpio_pin_get(port_a, ACK_PIN);
            if (ack < 0) {
                record_error(ack);
            } else {
                if (ack == 1 && trigger_debug[ACK_LEVEL] == 0) {
                    trigger_debug[ACK_COUNT]++;
                }
                trigger_debug[ACK_LEVEL] = (uint32_t)ack;
            }
        }

        command = trigger_debug[POWER_COMMAND];
        if (command != 0) {
            trigger_debug[POWER_COMMAND] = 0;
        }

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
                       trigger_debug[ACK_LEVEL] == 0 && now >= next_trigger_time) {
                ret = gpio_pin_set(port_a, TRIGGER_PIN, 1);
                record_error(ret);
                if (ret == 0) {
                    trigger_debug[TRIGGER_LEVEL] = 1;
                    trigger_debug[TRIGGER_COUNT]++;
                    pulse_end = now + TRIGGER_DURATION_MS;
                    next_trigger_time = now + TRIGGER_GUARD_MS;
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
