
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

/* Button nodes from Devicetree */
#define BUTTON0_NODE DT_ALIAS(sw0)
#define BUTTON1_NODE DT_ALIAS(sw1)

/* Debounce interval in milliseconds */
#define DEBOUNCE_TIME_MS 150

/* Button event flags */
#define BUTTON0_EVENT BIT(0)
#define BUTTON1_EVENT BIT(1)

/* GPIO descriptions from Devicetree */
static const struct gpio_dt_spec button0 =
    GPIO_DT_SPEC_GET(BUTTON0_NODE, gpios);

static const struct gpio_dt_spec button1 =
    GPIO_DT_SPEC_GET(BUTTON1_NODE, gpios);

/* Callback structures */
static struct gpio_callback button0_cb;
static struct gpio_callback button1_cb;

/* Semaphore used to wake up the main thread */
K_SEM_DEFINE(button_sem, 0, 1);

/* Pending button events shared with interrupt callbacks */
static atomic_t pending_events;

/* GPIO interrupt callback */
static void button_callback(const struct device *port,
                            struct gpio_callback *cb,
                            gpio_port_pins_t pins)
{
    ARG_UNUSED(port);
    ARG_UNUSED(cb);

    if (pins & BIT(button0.pin)) {
        atomic_or(&pending_events, BUTTON0_EVENT);
    }

    if (pins & BIT(button1.pin)) {
        atomic_or(&pending_events, BUTTON1_EVENT);
    }

    /* Wake the main thread */
    k_sem_give(&button_sem);
}

int main(void)
{
    int ret;
    int64_t last_button0_time = -DEBOUNCE_TIME_MS;
    int64_t last_button1_time = -DEBOUNCE_TIME_MS;

    printk("\nZephyr GPIO Interrupt Module Starting...\n");

    /* Check GPIO devices */
    if (!gpio_is_ready_dt(&button0) ||
        !gpio_is_ready_dt(&button1)) {
        printk("Error: GPIO device not ready\n");
        return 0;
    }

    /* Configure both buttons as inputs */
    ret = gpio_pin_configure_dt(&button0, GPIO_INPUT);

    if (ret < 0) {
        printk("Error configuring BTN0: %d\n", ret);
        return 0;
    }

    ret = gpio_pin_configure_dt(&button1, GPIO_INPUT);

    if (ret < 0) {
        printk("Error configuring BTN1: %d\n", ret);
        return 0;
    }

    /* Initialize and register GPIO callbacks */
    gpio_init_callback(&button0_cb,
                       button_callback,
                       BIT(button0.pin));

    gpio_init_callback(&button1_cb,
                       button_callback,
                       BIT(button1.pin));

    ret = gpio_add_callback(button0.port, &button0_cb);

    if (ret < 0) {
        printk("Error registering BTN0 callback: %d\n", ret);
        return 0;
    }

    ret = gpio_add_callback(button1.port, &button1_cb);

    if (ret < 0) {
        printk("Error registering BTN1 callback: %d\n", ret);
        return 0;
    }

    /* Enable interrupts when buttons are pressed */
    ret = gpio_pin_interrupt_configure_dt(
        &button0, GPIO_INT_EDGE_TO_ACTIVE);

    if (ret < 0) {
        printk("Error enabling BTN0 interrupt: %d\n", ret);
        return 0;
    }

    ret = gpio_pin_interrupt_configure_dt(
        &button1, GPIO_INT_EDGE_TO_ACTIVE);

    if (ret < 0) {
        printk("Error enabling BTN1 interrupt: %d\n", ret);
        return 0;
    }

    printk("GPIO interrupts configured successfully\n");
    printk("Press BTN0 or BTN1...\n");

    while (1) {

        /* Sleep until an interrupt signals an event */
        k_sem_take(&button_sem, K_FOREVER);

        /* Retrieve and clear pending events atomically */
        atomic_val_t events = atomic_set(&pending_events, 0);

        int64_t current_time = k_uptime_get();

        /* Handle Button 0 */
        if (events & BUTTON0_EVENT) {

            if ((current_time - last_button0_time) >=
                DEBOUNCE_TIME_MS) {

                if (gpio_pin_get_dt(&button0) == 1) {
                    printk("Button 0 INTERRUPT detected\n");
                    last_button0_time = current_time;
                }
            }
        }

        /* Handle Button 1 */
        if (events & BUTTON1_EVENT) {

            if ((current_time - last_button1_time) >=
                DEBOUNCE_TIME_MS) {

                if (gpio_pin_get_dt(&button1) == 1) {
                    printk("Button 1 INTERRUPT detected\n");
                    last_button1_time = current_time;
                }
            }
        }
    }

    return 0;
}
