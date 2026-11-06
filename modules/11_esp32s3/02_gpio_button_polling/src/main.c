
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>

#define BUTTON_NODE DT_ALIAS(sw0)

#if !DT_NODE_EXISTS(BUTTON_NODE)
#error "BOOT button alias sw0 not found"
#endif

#define POLL_INTERVAL_MS 25

static const struct gpio_dt_spec button =
    GPIO_DT_SPEC_GET(BUTTON_NODE, gpios);

int main(void)
{
    int ret;
    int pressed;
    int previous_state;

    printk("\nESP32-S3 GPIO Button Polling\n");

    if (!gpio_is_ready_dt(&button)) {
        printk("ERROR: GPIO device not ready\n");
        return 0;
    }

    ret = gpio_pin_configure_dt(&button, GPIO_INPUT);

    if (ret < 0) {
        printk("GPIO configuration failed: %d\n", ret);
        return 0;
    }

    printk("BOOT button initialized\n");

    previous_state = gpio_pin_get_dt(&button);

    if (previous_state < 0) {
        printk("Initial GPIO read failed\n");
        return 0;
    }

    while (1) {

        pressed = gpio_pin_get_dt(&button);

        if (pressed < 0) {
            printk("GPIO read failed: %d\n", pressed);
            break;
        }

        if (pressed != previous_state) {

            if (pressed == 1) {
                printk("BOOT button PRESSED at %lld ms\n",
                       (long long)k_uptime_get());
            } else {
                printk("BOOT button RELEASED at %lld ms\n",
                       (long long)k_uptime_get());
            }

            previous_state = pressed;
        }

        k_msleep(POLL_INTERVAL_MS);
    }

    return 0;
}
