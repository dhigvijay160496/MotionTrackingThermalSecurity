
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/vl53l0x.h>
#include <stdint.h>

/* GPIO devices */

static const struct device *port_a =
    DEVICE_DT_GET(DT_NODELABEL(gpioa));

static const struct device *port_b =
    DEVICE_DT_GET(DT_NODELABEL(gpiob));

/* Distance sensor device */

static const struct device *vl53_dev =
    DEVICE_DT_GET(DT_NODELABEL(vl53l0x));

/* Power control GPIOs */

#define EN_SW_CAM       7
#define EN_REG_CAM      8
#define EN_SW_SERVO     0
#define EN_REG_SERVO    1

/* Debugger variables */

volatile uint32_t bringup_counter = 0;

volatile uint32_t gpio_init_done = 0;
volatile int32_t gpio_error = 0;

volatile uint32_t vl53_ready = 0;

/* Distance measurement results */

volatile int32_t fetch_error = -999;
volatile int32_t channel_error = -999;
volatile int32_t status_error = -999;

volatile int32_t distance_mm = -1;
volatile int32_t range_status = -1;

volatile uint32_t measurement_valid = 0;
volatile uint32_t measurement_count = 0;
volatile uint32_t valid_count = 0;


/* Main application */

int main(void)
{
    struct sensor_value distance;
    struct sensor_value status;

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

    gpio_init_done = 1;

    /*
     * XSHUT is controlled by the Zephyr
     * VL53L0X driver.
     *
     * Do not configure PC00 manually here.
     */

    /* Verify distance sensor initialization */

    if (!device_is_ready(vl53_dev))
    {
        vl53_ready = 0;
        return 0;
    }

    vl53_ready = 1;

    k_msleep(500);

    while (1)
    {
        /* Clear previous measurement status */

        measurement_valid = 0;

        distance_mm = -1;
        range_status = -1;

        channel_error = -999;
        status_error = -999;

        /* Request a new distance measurement */

        fetch_error = sensor_sample_fetch(vl53_dev);

        if (fetch_error == 0)
        {
            /* Retrieve distance in meters */

            channel_error = sensor_channel_get(
                vl53_dev,
                SENSOR_CHAN_DISTANCE,
                &distance);

            if (channel_error == 0)
            {
                /*
                 * Convert meters to millimeters.
                 *
                 * val1 contains whole meters.
                 * val2 contains millionths of a meter.
                 */

                distance_mm =
                    (distance.val1 * 1000)
                    + (distance.val2 / 1000);
            }

            /* Retrieve measurement quality status */

            status_error = sensor_channel_get(
                vl53_dev,
                (enum sensor_channel)
                SENSOR_CHAN_VL53L0X_RANGE_STATUS,
                &status);

            if (status_error == 0)
            {
                range_status = status.val1;
            }

            /* Accept only valid distance readings */

            if ((channel_error == 0) &&
                (status_error == 0) &&
                (range_status == 0))
            {
                measurement_valid = 1;

                valid_count = valid_count + 1;
            }
        }

        /* Update debugger counters */

        measurement_count = measurement_count + 1;

        bringup_counter = bringup_counter + 1;

        /* Take one measurement every second */

        k_msleep(1000);
    }

    return 0;
}
