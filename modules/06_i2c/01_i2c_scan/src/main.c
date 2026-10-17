
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Get the onboard I2C sensor from Devicetree */
#define SENSOR_NODE DT_NODELABEL(si7021)

/* Sensor device */
static const struct device *sensor_dev =
    DEVICE_DT_GET(SENSOR_NODE);

int main(void)
{
    int ret;

    struct sensor_value temperature;
    struct sensor_value humidity;

    int32_t temperature_mc;
    int32_t humidity_mpercent;

    printk("\nZephyr I2C Sensor Test\n");

    /* Verify sensor driver initialization */
    if (!device_is_ready(sensor_dev)) {
        printk("Error: I2C sensor not ready\n");
        return 0;
    }

    printk("I2C sensor initialized successfully\n");
    printk("Sensor address: 0x40\n");

    while (1) {

        /* Request a new measurement */
        ret = sensor_sample_fetch(sensor_dev);

        if (ret < 0) {
            printk("Sensor sample fetch failed: %d\n", ret);
            k_msleep(2000);
            continue;
        }

        /* Read temperature */
        ret = sensor_channel_get(
            sensor_dev,
            SENSOR_CHAN_AMBIENT_TEMP,
            &temperature
        );

        if (ret < 0) {
            printk("Temperature read failed: %d\n", ret);
            k_msleep(2000);
            continue;
        }

        /* Read relative humidity */
        ret = sensor_channel_get(
            sensor_dev,
            SENSOR_CHAN_HUMIDITY,
            &humidity
        );

        if (ret < 0) {
            printk("Humidity read failed: %d\n", ret);
            k_msleep(2000);
            continue;
        }

        /* Convert to milli-units */
        temperature_mc = sensor_value_to_milli(&temperature);
        humidity_mpercent = sensor_value_to_milli(&humidity);

        printk("-----------------------------\n");

        printk("Temperature: %ld mC\n",
               (long)temperature_mc);

        printk("Humidity: %ld milli-percent\n",
               (long)humidity_mpercent);

        /* Take another measurement after 2 seconds */
        k_msleep(2000);
    }

    return 0;
}
