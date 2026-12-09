
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <stdint.h>

/* GPIO devices */

static const struct device *port_a =
    DEVICE_DT_GET(DT_NODELABEL(gpioa));

static const struct device *port_b =
    DEVICE_DT_GET(DT_NODELABEL(gpiob));

static const struct device *port_c =
    DEVICE_DT_GET(DT_NODELABEL(gpioc));

/* I2C device */

static const struct device *i2c_dev =
    DEVICE_DT_GET(DT_NODELABEL(i2c0));

/* Power control GPIOs */

#define EN_SW_CAM       7
#define EN_REG_CAM      8
#define EN_SW_SERVO     0
#define EN_REG_SERVO    1

/* Distance sensor shutdown GPIO */

#define VL53_XSHUT      0

/* Thermal sensor addresses */

#define AMG_ADDR_1      0x68
#define AMG_ADDR_2      0x69

/* Thermistor register */

#define AMG_TTHL        0x0E

/* Debugger variables */

volatile uint32_t bringup_counter = 0;

volatile uint32_t gpio_init_done = 0;
volatile int32_t gpio_error = 0;

volatile uint32_t i2c_ready = 0;
volatile uint32_t scan_count = 0;

/* Sensor test results */

volatile int32_t result_0x68 = -999;
volatile int32_t result_0x69 = -999;

volatile uint32_t data_0x68 = 0;
volatile uint32_t data_0x69 = 0;

volatile uint32_t amg_address = 0;


/* Main application */

int main(void)
{
    uint8_t read_data;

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

    if (!device_is_ready(port_c))
    {
        gpio_error = -3;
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

    /* Keep VL53L0X in hardware shutdown */

    gpio_error = gpio_pin_configure(
        port_c, VL53_XSHUT, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    gpio_init_done = 1;

    /* Check I2C peripheral */

    if (!device_is_ready(i2c_dev))
    {
        i2c_ready = 0;
        return 0;
    }

    i2c_ready = 1;

    /* Allow sensor startup time */

    k_msleep(500);

    while (1)
    {
        /* Clear previous address detection */

        amg_address = 0;

        /* Test address 0x68 */

        read_data = 0;

        result_0x68 = i2c_reg_read_byte(
            i2c_dev,
            AMG_ADDR_1,
            AMG_TTHL,
            &read_data);

        if (result_0x68 == 0)
        {
            data_0x68 = read_data;
            amg_address = AMG_ADDR_1;
        }
        else
        {
            data_0x68 = 0;
        }

        /* Test address 0x69 */

        read_data = 0;

        result_0x69 = i2c_reg_read_byte(
            i2c_dev,
            AMG_ADDR_2,
            AMG_TTHL,
            &read_data);

        if (result_0x69 == 0)
        {
            data_0x69 = read_data;
            amg_address = AMG_ADDR_2;
        }
        else
        {
            data_0x69 = 0;
        }

        /* Update debugger counters */

        scan_count = scan_count + 1;

        bringup_counter = bringup_counter + 1;

        /* Repeat the test every second */

        k_msleep(1000);
    }

    return 0;
}
