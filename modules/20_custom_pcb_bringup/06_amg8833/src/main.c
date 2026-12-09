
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

/* I2C peripheral */

static const struct device *i2c_dev =
    DEVICE_DT_GET(DT_NODELABEL(i2c0));

/* Power control GPIOs */

#define EN_SW_CAM       7
#define EN_REG_CAM      8
#define EN_SW_SERVO     0
#define EN_REG_SERVO    1

#define VL53_XSHUT      0

/* AMG8833 configuration */

#define AMG_ADDRESS     0x68
#define AMG_TTHL        0x0E
#define AMG_PIXEL_BASE  0x80

#define PIXEL_COUNT     64
#define PIXEL_BYTES     128

/* Debugger variables */

volatile uint32_t bringup_counter = 0;

volatile uint32_t gpio_init_done = 0;
volatile int32_t gpio_error = 0;

volatile uint32_t i2c_ready = 0;

volatile int32_t thermistor_error = -999;
volatile int32_t pixel_error = -999;

volatile uint32_t frame_count = 0;
volatile uint32_t frame_valid = 0;

/* Thermistor temperature */

volatile uint32_t thermistor_raw = 0;
volatile int32_t thermistor_x16 = 0;

/* Thermal pixel temperatures */

volatile int32_t pixel_x4[PIXEL_COUNT] = {0};

/* Frame statistics */

volatile int32_t min_temp_x4 = 0;
volatile int32_t max_temp_x4 = 0;

volatile uint32_t max_pixel_index = 0;
volatile uint32_t max_pixel_row = 0;
volatile uint32_t max_pixel_col = 0;


/* Convert thermistor sign-magnitude data */

static int32_t decode_thermistor(uint16_t raw)
{
    int32_t temperature;

    temperature = raw & 0x07FF;

    /* Bit 11 indicates a negative temperature */

    if ((raw & 0x0800) != 0)
    {
        temperature = -temperature;
    }

    return temperature;
}


/* Convert 12-bit two's complement pixel data */

static int32_t decode_pixel(uint16_t raw)
{
    int32_t temperature;

    temperature = raw & 0x0FFF;

    if ((temperature & 0x0800) != 0)
    {
        temperature = temperature - 4096;
    }

    return temperature;
}


/* Main application */

int main(void)
{
    uint8_t thermistor_data[2];

    uint8_t pixel_data[PIXEL_BYTES];

    uint16_t raw_value;

    int32_t temperature;

    int32_t minimum;
    int32_t maximum;

    uint32_t hottest_pixel;

    uint32_t i;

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

    /* Keep distance sensor disabled */

    gpio_error = gpio_pin_configure(
        port_c, VL53_XSHUT, GPIO_OUTPUT_LOW);

    if (gpio_error != 0)
    {
        return 0;
    }

    gpio_init_done = 1;

    /* Verify I2C peripheral */

    if (!device_is_ready(i2c_dev))
    {
        return 0;
    }

    i2c_ready = 1;

    /* Allow sensor startup */

    k_msleep(500);

    while (1)
    {
        frame_valid = 0;

        /* Read both thermistor bytes */

        thermistor_error = i2c_burst_read(
            i2c_dev,
            AMG_ADDRESS,
            AMG_TTHL,
            thermistor_data,
            2);

        if (thermistor_error == 0)
        {
            raw_value =
                ((uint16_t)thermistor_data[1] << 8)
                | thermistor_data[0];

            thermistor_raw = raw_value & 0x0FFF;

            thermistor_x16 =
                decode_thermistor(raw_value);
        }

        /* Read all 64 thermal pixels */

        pixel_error = i2c_burst_read(
            i2c_dev,
            AMG_ADDRESS,
            AMG_PIXEL_BASE,
            pixel_data,
            PIXEL_BYTES);

        if (pixel_error == 0)
        {
            minimum = INT32_MAX;
            maximum = INT32_MIN;
            hottest_pixel = 0;

            /* Process all 64 pixels */

            for (i = 0; i < PIXEL_COUNT; i++)
            {
                /* Combine lower and upper bytes */

                raw_value =
                    ((uint16_t)pixel_data[2 * i + 1] << 8)
                    | pixel_data[2 * i];

                /* Decode signed temperature */

                temperature =
                    decode_pixel(raw_value);

                pixel_x4[i] = temperature;

                /* Find minimum temperature */

                if (temperature < minimum)
                {
                    minimum = temperature;
                }

                /* Find maximum temperature */

                if (temperature > maximum)
                {
                    maximum = temperature;
                    hottest_pixel = i;
                }
            }

            /* Store frame statistics */

            min_temp_x4 = minimum;
            max_temp_x4 = maximum;

            max_pixel_index = hottest_pixel;

            max_pixel_row = hottest_pixel / 8;
            max_pixel_col = hottest_pixel % 8;

            frame_count = frame_count + 1;

            frame_valid = 1;
        }

        bringup_counter = bringup_counter + 1;

        /* Read one thermal frame every second */

        k_msleep(1000);
    }

    return 0;
}
