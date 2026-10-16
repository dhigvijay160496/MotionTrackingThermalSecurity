
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>

/* Get button nodes from Devicetree */
#define BUTTON0_NODE DT_ALIAS(sw0)
#define BUTTON1_NODE DT_ALIAS(sw1)

/* Get GPIO configuration for both buttons */
static const struct gpio_dt_spec button0 =
    GPIO_DT_SPEC_GET(BUTTON0_NODE, gpios);

static const struct gpio_dt_spec button1 =
    GPIO_DT_SPEC_GET(BUTTON1_NODE, gpios);

int main(void)
{
    int ret;
    int button0_state;
    int button1_state;

    int previous_button0_state;
    int previous_button1_state;

    printk("\nZephyr GPIO Button Input Starting...\n");

    /* Check if GPIO devices are ready */
    if (!gpio_is_ready_dt(&button0)) {
        printk("Error: Button 0 GPIO not ready\n");
        return 0;
    }

    if (!gpio_is_ready_dt(&button1)) {
        printk("Error: Button 1 GPIO not ready\n");
        return 0;
    }

    /* Configure Button 0 as input */
    ret = gpio_pin_configure_dt(&button0, GPIO_INPUT);

    if (ret < 0) {
        printk("Error: Button 0 configuration failed\n");
        return 0;
    }

    /* Configure Button 1 as input */
    ret = gpio_pin_configure_dt(&button1, GPIO_INPUT);

    if (ret < 0) {
        printk("Error: Button 1 configuration failed\n");
        return 0;
    }

    printk("Both buttons configured successfully\n");

    /* Read initial button states */
    previous_button0_state = gpio_pin_get_dt(&button0);
    previous_button1_state = gpio_pin_get_dt(&button1);

    if (previous_button0_state < 0 ||
        previous_button1_state < 0) {
        printk("Error: Initial button read failed\n");
        return 0;
    }

    while (1) {

        /* Read current button states */
        button0_state = gpio_pin_get_dt(&button0);
        button1_state = gpio_pin_get_dt(&button1);

        if (button0_state < 0 || button1_state < 0) {
            printk("Error: GPIO read failed\n");
            break;
        }

        /* Check Button 0 for state change */
        if (button0_state != previous_button0_state) {

            if (button0_state == 1) {
                printk("Button 0 PRESSED\n");
            } else {
                printk("Button 0 RELEASED\n");
            }

            previous_button0_state = button0_state;
        }

        /* Check Button 1 for state change */
        if (button1_state != previous_button1_state) {

            if (button1_state == 1) {
                printk("Button 1 PRESSED\n");
            } else {
                printk("Button 1 RELEASED\n");
            }

            previous_button1_state = button1_state;
        }

        /* Poll buttons every 100 milliseconds */
        k_msleep(100);
    }

    return 0;
}
