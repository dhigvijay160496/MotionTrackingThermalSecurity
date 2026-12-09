
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <stdint.h>

/* GPIO devices */

static const struct device *port_a =
    DEVICE_DT_GET(DT_NODELABEL(gpioa));

static const struct device *port_b =
    DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* Power control GPIOs */

#define EN_SW_CAM       7
#define EN_REG_CAM      8
#define EN_SW_SERVO     0
#define EN_REG_SERVO    1

/* MG24 LED */

#define LED2_PIN        6

/* Debugger variables */

volatile uint32_t bringup_counter = 0;

volatile uint32_t gpio_init_done = 0;
volatile int32_t gpio_error = 0;

/*
 * LED operating modes:
 *
 * 0 - OFF
 * 1 - ON
 * 2 - Blinking
 */

volatile uint32_t led_mode = 0;
volatile uint32_t led_state = 0;


/* Main application */

int main(void)
{
    /* Verify GPIO devices */

    if (!device_is_ready(port_a))
    {
        gpio_error = -1;
        return 0;
    }

    if (!device_is_ready(port_b))
    {
        gpio_error = -2;
        return 0;
    }

    /* Disable camera load switch */

    gpio_error = gpio_pin_configure(
        port_a, EN_SW_CAM, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Disable servo load switch */

    gpio_error = gpio_pin_configure(
        port_b, EN_SW_SERVO, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Disable camera regulator */

    gpio_error = gpio_pin_configure(
        port_a, EN_REG_CAM, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Disable servo regulator */

    gpio_error = gpio_pin_configure(
        port_b, EN_REG_SERVO, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    /* Configure LED2 as an output */

    gpio_error = gpio_pin_configure(
        port_a, LED2_PIN, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    gpio_init_done = 1;

    while (1)
    {
        /* Mode 0: LED OFF */

        if (led_mode == 0)
        {
            led_state = 0;
        }

        /* Mode 1: LED ON */

        else if (led_mode == 1)
        {
            led_state = 1;
        }

        /* Mode 2: LED blinking */

        else if (led_mode == 2)
        {
            if (led_state == 0)
            {
                led_state = 1;
            }
            else
            {
                led_state = 0;
            }
        }

        /* Invalid mode: keep LED OFF */

        else
        {
            led_state = 0;
        }

        /* Update physical LED output */

        gpio_error = gpio_pin_set_raw(
            port_a, LED2_PIN, led_state);

        if (gpio_error != 0)
        {
            return 0;
        }

        /* Update heartbeat counter */

        bringup_counter = bringup_counter + 1;

        /* Wait 500 milliseconds */

        k_msleep(500);
    }

    return 0;
}
