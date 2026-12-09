#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <stdint.h>

#include "diagnostic_led.h"

#define LED_PIN 8 /* GPIO40 = port 1, local pin 8 */
#define LED_STEP_MS 50U
#define LED_PULSE_MS 150U
#define LED_GAP_MS 900U

static const struct device *const led_port = DEVICE_DT_GET(DT_NODELABEL(gpio1));
static atomic_t led_stage = ATOMIC_INIT(DIAG_LED_BOOT);
K_SEM_DEFINE(led_start, 0, 1);
K_SEM_DEFINE(led_changed, 0, 1);

int diagnostic_led_init(void)
{
    int result;

    if (!device_is_ready(led_port)) {
        return -ENODEV;
    }
    result = gpio_pin_configure(led_port, LED_PIN, GPIO_OUTPUT_ACTIVE);
    if (result == 0) {
        k_sem_give(&led_start);
    }
    return result;
}

void diagnostic_led_set(enum diag_led_stage stage)
{
    if (atomic_get(&led_stage) != (atomic_val_t)stage) {
        atomic_set(&led_stage, stage);
        k_sem_give(&led_changed);
    }
}

static void led_thread(void *a, void *b, void *c)
{
    int previous = 0;
    uint32_t start = 0;

    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    k_sem_take(&led_start, K_FOREVER);

    while (1) {
        int stage = (int)atomic_get(&led_stage);
        uint32_t now = k_uptime_get_32();
        uint32_t elapsed;
        uint32_t phase;
        int on;

        if (stage != previous) {
            previous = stage;
            start = now;
        }
        elapsed = now - start;

        if (stage == DIAG_LED_UPLOAD_OK) {
            on = 1;
        } else if (stage == DIAG_LED_FAILURE) {
            on = ((elapsed / 100U) % 2U) == 0U;
        } else {
            /* 1 to 5 flashes followed by a longer gap. */
            uint32_t burst_ms = (uint32_t)stage * 2U * LED_PULSE_MS;
            phase = elapsed % (burst_ms + LED_GAP_MS);
            on = phase < burst_ms && (phase % (2U * LED_PULSE_MS)) < LED_PULSE_MS;
        }
        gpio_pin_set(led_port, LED_PIN, on);
        /* Independent of the blocking capture/upload path. */
        k_sem_take(&led_changed, K_MSEC(LED_STEP_MS));
    }
}

K_THREAD_DEFINE(diag_led_thread_id, 1024, led_thread,
                NULL, NULL, NULL, 8, 0, 0);
