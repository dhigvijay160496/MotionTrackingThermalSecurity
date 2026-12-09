
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/vl53l0x.h>
#include <stdint.h>

/* GPIO devices */

static const struct device *port_a =
    DEVICE_DT_GET(DT_NODELABEL(gpioa));

static const struct device *port_b =
    DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* I2C peripheral */

static const struct device *i2c_dev =
    DEVICE_DT_GET(DT_NODELABEL(i2c0));

/* Distance sensor */

static const struct device *vl53_dev =
    DEVICE_DT_GET(DT_NODELABEL(vl53l0x));

/* Power control GPIOs */

#define EN_SW_CAM       7
#define EN_REG_CAM      8
#define EN_SW_SERVO     0
#define EN_REG_SERVO    1

/* Reversed LED2 must remain OFF */

#define LED2_PIN        6

/* AMG8833 registers */

#define AMG_ADDRESS     0x68
#define AMG_TTHL        0x0E
#define AMG_PIXEL_BASE  0x80

#define PIXEL_COUNT     64
#define PIXEL_BYTES     128

/* General debugger variables */

volatile uint32_t bringup_counter = 0;
volatile uint32_t gpio_init_done = 0;
volatile int32_t gpio_error = 0;

volatile uint32_t i2c_ready = 0;
volatile uint32_t vl53_ready = 0;

/* AMG8833 debugger variables */

volatile int32_t thermistor_error = -999;
volatile int32_t pixel_error = -999;

volatile uint32_t thermistor_raw = 0;
volatile int32_t thermistor_x16 = 0;

volatile int32_t pixel_x4[PIXEL_COUNT] = {0};

volatile int32_t min_temp_x4 = 0;
volatile int32_t max_temp_x4 = 0;

volatile uint32_t max_pixel_index = 0;
volatile uint32_t max_pixel_row = 0;
volatile uint32_t max_pixel_col = 0;

volatile uint32_t frame_valid = 0;
volatile uint32_t frame_count = 0;

/* VL53L0X debugger variables */

volatile int32_t fetch_error = -999;
volatile int32_t channel_error = -999;
volatile int32_t status_error = -999;

volatile int32_t distance_mm = -1;
volatile int32_t range_status = -1;

volatile uint32_t measurement_valid = 0;
volatile uint32_t measurement_count = 0;
volatile uint32_t valid_count = 0;

/* Combined acquisition status */

volatile uint32_t acquisition_busy = 0;
volatile uint32_t combined_valid = 0;
volatile uint32_t combined_count = 0;


/* =========================================
 * Initialize GPIOs
 * ========================================= */

static int initialize_gpio(void)
{
    int result;

    if (!device_is_ready(port_a))
    {
        return -1;
    }

    if (!device_is_ready(port_b))
    {
        return -2;
    }

    /* Disable camera load switch */

    result = gpio_pin_configure(
        port_a, EN_SW_CAM, GPIO_OUTPUT_LOW);

    if (result != 0)
    {
        return result;
    }

    /* Disable servo load switch */

    result = gpio_pin_configure(
        port_b, EN_SW_SERVO, GPIO_OUTPUT_LOW);

    if (result != 0)
    {
        return result;
    }

    /* Disable camera regulator */

    result = gpio_pin_configure(
        port_a, EN_REG_CAM, GPIO_OUTPUT_LOW);

    if (result != 0)
    {
        return result;
    }

    /* Disable servo regulator */

    result = gpio_pin_configure(
        port_b, EN_REG_SERVO, GPIO_OUTPUT_LOW);

    if (result != 0)
    {
        return result;
    }

    /* Keep reversed LED2 OFF */

    result = gpio_pin_configure(
        port_a, LED2_PIN, GPIO_OUTPUT_LOW);

    if (result != 0)
    {
        return result;
    }

    return 0;
}


/* =========================================
 * Decode thermistor temperature
 * ========================================= */

static int32_t decode_thermistor(uint16_t raw)
{
    int32_t temperature;

    temperature = raw & 0x07FF;

    if ((raw & 0x0800) != 0)
    {
        temperature = -temperature;
    }

    return temperature;
}


/* =========================================
 * Decode thermal pixel temperature
 * ========================================= */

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


/* =========================================
 * Read AMG8833 thermistor
 * ========================================= */

static void read_thermistor(void)
{
    uint8_t data[2];
    uint16_t raw_value;

    thermistor_error = i2c_burst_read(
        i2c_dev,
        AMG_ADDRESS,
        AMG_TTHL,
        data,
        2);

    if (thermistor_error == 0)
    {
        raw_value =
            ((uint16_t)data[1] << 8)
            | data[0];

        thermistor_raw = raw_value & 0x0FFF;

        thermistor_x16 =
            decode_thermistor(raw_value);
    }
}


/* =========================================
 * Read AMG8833 thermal frame
 * ========================================= */

static void read_thermal_frame(void)
{
    uint8_t data[PIXEL_BYTES];

    uint16_t raw_value;

    int32_t temperature;
    int32_t minimum;
    int32_t maximum;

    uint32_t hottest_pixel;
    uint32_t i;

    frame_valid = 0;

    /* Read all 128 pixel bytes */

    pixel_error = i2c_burst_read(
        i2c_dev,
        AMG_ADDRESS,
        AMG_PIXEL_BASE,
        data,
        PIXEL_BYTES);

    if (pixel_error != 0)
    {
        return;
    }

    minimum = INT32_MAX;
    maximum = INT32_MIN;

    hottest_pixel = 0;

    /* Process all 64 pixels */

    for (i = 0; i < PIXEL_COUNT; i++)
    {
        raw_value =
            ((uint16_t)data[2 * i + 1] << 8)
            | data[2 * i];

        temperature = decode_pixel(raw_value);

        pixel_x4[i] = temperature;

        /* Find coldest pixel */

        if (temperature < minimum)
        {
            minimum = temperature;
        }

        /* Find hottest pixel */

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


/* =========================================
 * Read VL53L0X distance
 * ========================================= */

static void read_distance(void)
{
    struct sensor_value distance;
    struct sensor_value status;

    measurement_valid = 0;

    distance_mm = -1;
    range_status = -1;

    channel_error = -999;
    status_error = -999;

    /* Request a new measurement */

    fetch_error = sensor_sample_fetch(vl53_dev);

    if (fetch_error == 0)
    {
        /* Retrieve distance */

        channel_error = sensor_channel_get(
            vl53_dev,
            SENSOR_CHAN_DISTANCE,
            &distance);

        if (channel_error == 0)
        {
            distance_mm =
                (distance.val1 * 1000)
                + (distance.val2 / 1000);
        }

        /* Retrieve range status */

        status_error = sensor_channel_get(
            vl53_dev,
            (enum sensor_channel)
            SENSOR_CHAN_VL53L0X_RANGE_STATUS,
            &status);

        if (status_error == 0)
        {
            range_status = status.val1;
        }

        /* Validate distance measurement */

        if ((channel_error == 0) &&
            (status_error == 0) &&
            (range_status == 0))
        {
            measurement_valid = 1;

            valid_count = valid_count + 1;
        }
    }

    measurement_count = measurement_count + 1;
}


/* =========================================
 * Main application
 * ========================================= */

int main(void)
{
    /* Initialize GPIOs */

    gpio_error = initialize_gpio();

    if (gpio_error != 0)
    {
        return 0;
    }

    gpio_init_done = 1;

    /* Check I2C peripheral */

    if (device_is_ready(i2c_dev))
    {
        i2c_ready = 1;
    }

    /* Check distance sensor */

    if (device_is_ready(vl53_dev))
    {
        vl53_ready = 1;
    }

    /*
     * The VL53L0X driver controls XSHUT.
     * Do not configure PC00 manually.
     */

    /* Allow sensors to settle */

    k_msleep(500);

    while (1)
    {
        acquisition_busy = 1;

        combined_valid = 0;

        /* Read AMG8833 */

        if (i2c_ready == 1)
        {
            read_thermistor();

            read_thermal_frame();
        }

        /* Read VL53L0X */

        if (vl53_ready == 1)
        {
            read_distance();
        }

        /* Check both sensor results */

        if ((frame_valid == 1) &&
            (thermistor_error == 0) &&
            (measurement_valid == 1))
        {
            combined_valid = 1;

            combined_count = combined_count + 1;
        }

        /* Update application counter */

        bringup_counter = bringup_counter + 1;

        acquisition_busy = 0;

        /* Wait before the next acquisition */

        k_msleep(1000);
    }

    return 0;
}
