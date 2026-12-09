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

/* Maximum regulator ON time */
#define TEST_DURATION_MS 60000

/* Existing debug variables */
volatile uint32_t bringup_counter = 0;
volatile int32_t gpio_error = 0;
volatile uint32_t gpio_init_done = 0;

/* New power control variables */
volatile uint32_t power_command = 0;
volatile uint32_t power_state = 0;

/* Remaining regulator ON time */
volatile uint32_t remaining_seconds = 0;


/* Function to disable both regulators */
static int disable_regulators(void)
{
    int camera_error;
    int servo_error;

    camera_error = gpio_pin_set_raw(
        port_a, EN_REG_CAM, 0);

    servo_error = gpio_pin_set_raw(
        port_b, EN_REG_SERVO, 0);

    if (camera_error != 0)
    {
        return camera_error;
    }

    if (servo_error != 0)
    {
        return servo_error;
    }

    return 0;
}


int main(void)
{
    uint32_t command;
    int64_t shutdown_time = 0;
    int64_t time_left;

    /* Verify GPIO Port A */
    if (!device_is_ready(port_a))
    {
        gpio_error = -1;
        return 0;
    }

    /* Verify GPIO Port B */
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

    gpio_init_done = 1;

    while (1)
    {
        /* Read and clear the debugger command */
        command = power_command;
        power_command = 0;

        /* Command 3: Disable both regulators */
        if (command == 3)
        {
            gpio_error = disable_regulators();

            if (gpio_error == 0)
            {
                power_state = 0;
                remaining_seconds = 0;
            }
        }

        /* Only allow enabling when both are OFF */
        else if (power_state == 0)
        {
            /* Command 1: Camera regulator */
            if (command == 1)
            {
                gpio_error = gpio_pin_set_raw(
                    port_a, EN_REG_CAM, 1);

                if (gpio_error == 0)
                {
                    power_state = 1;

                    shutdown_time =
                        k_uptime_get() + TEST_DURATION_MS;
                }
            }

            /* Command 2: Servo regulator */
            else if (command == 2)
            {
                gpio_error = gpio_pin_set_raw(
                    port_b, EN_REG_SERVO, 1);

                if (gpio_error == 0)
                {
                    power_state = 2;

                    shutdown_time =
                        k_uptime_get() + TEST_DURATION_MS;
                }
            }
        }

        /* Check automatic shutdown timer */
        if (power_state != 0)
        {
            time_left = shutdown_time - k_uptime_get();

            if (time_left <= 0)
            {
                gpio_error = disable_regulators();

                if (gpio_error == 0)
                {
                    power_state = 0;
                    remaining_seconds = 0;
                }
            }
            else
            {
                remaining_seconds =
                    (uint32_t)((time_left + 999) / 1000);
            }
        }

        /* Attempt safe shutdown if a GPIO error occurs */
        if (gpio_error != 0)
        {
            disable_regulators();
            return 0;
        }

        /* Firmware heartbeat */
        bringup_counter = bringup_counter + 1;

        k_msleep(1000);
    }

    return 0;
}