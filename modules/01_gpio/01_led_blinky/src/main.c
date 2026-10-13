
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>

/* Get LED configuration from Devicetree */
#define LED0_NODE DT_ALIAS(led0)

static const struct gpio_dt_spec led =
    GPIO_DT_SPEC_GET(LED0_NODE, gpios);

int main(void)
{
    int ret;

    printk("Zephyr GPIO LED Blinky Starting...\n");

    /* Verify GPIO controller is ready */
    if (!gpio_is_ready_dt(&led)) {
        printk("Error: GPIO device not ready\n");
        return 0;
    }

    /* Configure LED initially OFF */
    ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);

    if (ret < 0) {
        printk("Error: LED configuration failed: %d\n", ret);
        return 0;
    }

    printk("LED configured successfully\n");

    while (1) {
        ret = gpio_pin_toggle_dt(&led);

        if (ret < 0) {
            printk("Error: LED toggle failed: %d\n", ret);
            break;
        }

        k_msleep(500);
    }

    return 0;
}
