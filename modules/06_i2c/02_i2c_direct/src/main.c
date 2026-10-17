
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Onboard sensor Devicetree node */
#define SENSOR_NODE DT_NODELABEL(si7021)

/* Command to read User Register 1 */
#define READ_USER_REG1 0xE7

/* Obtain sensor and I2C bus information */
static const struct device *sensor_dev =
    DEVICE_DT_GET(SENSOR_NODE);

static const struct i2c_dt_spec sensor_i2c =
    I2C_DT_SPEC_GET(SENSOR_NODE);

int main(void)
{
    int ret;
    uint8_t command = READ_USER_REG1;
    uint8_t register_value = 0;

    printk("\nZephyr Direct I2C Communication\n");

    if (!device_is_ready(sensor_dev)) {
        printk("Error: Sensor not ready\n");
        return 0;
    }

    if (!i2c_is_ready_dt(&sensor_i2c)) {
        printk("Error: I2C controller not ready\n");
        return 0;
    }

    printk("I2C controller ready\n");
    printk("Sensor address: 0x%02X\n", sensor_i2c.addr);

    while (1) {

        /* Write command, then read one register byte */
        ret = i2c_write_read_dt(
            &sensor_i2c,
            &command,
            sizeof(command),
            &register_value,
            sizeof(register_value)
        );

        if (ret < 0) {
            printk("I2C transaction failed: %d\n", ret);
        } else {
            printk("-----------------------------\n");
            printk("Command sent: 0x%02X\n", command);
            printk("Register value: 0x%02X\n",
                   register_value);
            printk("I2C transaction successful\n");
        }

        k_msleep(2000);
    }

    return 0;
}
