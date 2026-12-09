#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <stdint.h>

/* GPIO Port A */
static const struct device *port_a =
    DEVICE_DT_GET(DT_NODELABEL(gpioa));

/* GPIO Port B */
static const struct device *port_b =
    DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* Camera power control pins */
#define EN_SW_CAM       7
#define EN_REG_CAM      8

/* Servo power control pins */
#define EN_SW_SERVO     0
#define EN_REG_SERVO    1

/* Debug variables */
volatile uint32_t bringup_counter = 0;
volatile int32_t gpio_error = 0;
volatile uint32_t gpio_init_done = 0;

int main(void)
{
    /* Verify that GPIO Port A is ready */
    if (!device_is_ready(port_a))
    {
        gpio_error = -1;
        return 0;
    }

    /* Verify that GPIO Port B is ready */
    if (!device_is_ready(port_b))
    {
        gpio_error = -2;
        return 0;
    }

    /* Keep camera load switch OFF */
    gpio_error = gpio_pin_configure(
        port_a, EN_SW_CAM, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Keep servo load switch OFF */
    gpio_error = gpio_pin_configure(
        port_b, EN_SW_SERVO, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Keep camera regulator OFF */
    gpio_error = gpio_pin_configure(
        port_a, EN_REG_CAM, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Keep servo regulator OFF */
    gpio_error = gpio_pin_configure(
        port_b, EN_REG_SERVO, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* GPIO initialization completed */
    gpio_init_done = 1;

    while (1)
    {
        /* Heartbeat for debugger verification */
        bringup_counter = bringup_counter + 1;

        k_msleep(1000);
    }

    return 0;
}