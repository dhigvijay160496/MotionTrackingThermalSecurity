
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define SENSOR_NODE DT_NODELABEL(si7021)
#define READ_USER_REG1 0xE7

static const struct device *sensor_dev =
    DEVICE_DT_GET(SENSOR_NODE);

static const struct i2c_dt_spec sensor_i2c =
    I2C_DT_SPEC_GET(SENSOR_NODE);

int main(void)
{
    int ret;
    uint8_t command = READ_USER_REG1;
    uint8_t response;
    uint32_t success_count = 0;

    printk("\nI2C Scanner Diagnostic\n");

    if (!device_is_ready(sensor_dev) ||
        !i2c_is_ready_dt(&sensor_i2c)) {
        printk("ERROR: I2C sensor or controller not ready\n");
        return 0;
    }

    printk("Testing known device at 0x40\n");

    while (1) {
        response = 0;

        ret = i2c_write_read_dt(
            &sensor_i2c,
            &command,
            sizeof(command),
            &response,
            sizeof(response)
        );

        if (ret == 0) {
            success_count++;

            printk("-----------------------------\n");
            printk("Device address: 0x%02X\n",
                   sensor_i2c.addr);
            printk("User Register 1: 0x%02X\n",
                   response);
            printk("Successful reads: %u\n",
                   success_count);
        } else {
            printk("I2C read failed: %d\n", ret);
        }

        k_msleep(2000);
    }

    return 0;
}
