
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#include <stdbool.h>

/* Proximity detection thresholds */
#define OBJECT_DETECT_MM 250
#define OBJECT_CLEAR_MM  300

/* VL53L0X device-tree node */
#define VL53L0X_NODE DT_NODELABEL(vl53l0x)

/* Measurement interval */
#define MEASUREMENT_INTERVAL_MS 1000

/* Obtain sensor device from device tree */
static const struct device *vl53l0x_dev =
    DEVICE_DT_GET(VL53L0X_NODE);

int main(void)
{
    int ret;
    int count = 0;

    struct sensor_value distance;

    printk("\n================================\n");
    printk("VL53L0X Distance Measurement\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    /* Verify sensor initialization */
    if (!device_is_ready(vl53l0x_dev)) {
        printk("ERROR: VL53L0X device not ready\n");
        return 0;
    }

    printk("VL53L0X initialized successfully\n");
    printk("Starting distance measurements...\n\n");
    bool object_near = false;

    while (1) {

        /*
         * Trigger one distance measurement.
         * The driver handles the sensor's ranging sequence.
         */
        ret = sensor_sample_fetch(vl53l0x_dev);

        if (ret < 0) {
            printk("Measurement failed: %d\n", ret);

            k_msleep(MEASUREMENT_INTERVAL_MS);
            continue;
        }

        /*
         * Retrieve the measured distance.
         * Zephyr reports SENSOR_CHAN_DISTANCE in meters.
         */
        ret = sensor_channel_get(
            vl53l0x_dev,
            SENSOR_CHAN_DISTANCE,
            &distance
        );

        if (ret < 0) {
            printk("Distance read failed: %d\n", ret);

            k_msleep(MEASUREMENT_INTERVAL_MS);
            continue;
        }

        /*
         * Convert meters to millimeters.
         *
         * val1 = whole meters
         * val2 = fractional meters in millionths
         */
        int32_t distance_mm =
            (distance.val1 * 1000) +
            (distance.val2 / 1000);


        /* Detect an approaching object */
        if (!object_near && distance_mm <= OBJECT_DETECT_MM) {

            object_near = true;

            printk("\n*** OBJECT DETECTED ***\n");
            printk("Distance: %ld mm\n\n", (long)distance_mm);
        }

        /* Detect when the object moves away */
        else if (object_near && distance_mm >= OBJECT_CLEAR_MM) {

            object_near = false;

            printk("\n*** OBJECT CLEARED ***\n");
            printk("Distance: %ld mm\n\n", (long)distance_mm);
        }

        /* Display current detection state */
        printk("Object status: %s\n",
            object_near ? "NEAR" : "FAR");


        count++;

        printk("[Measurement %d]\n", count);

        printk("Distance: %ld mm\n",
               (long)distance_mm);

        printk("Distance: %ld.%01ld cm\n\n",
               (long)(distance_mm / 10),
               (long)(distance_mm % 10));

        k_msleep(MEASUREMENT_INTERVAL_MS);
    }

    return 0;
}
