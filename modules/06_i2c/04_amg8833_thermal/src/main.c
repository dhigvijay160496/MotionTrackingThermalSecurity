
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* I2C configuration */
#define I2C_NODE DT_NODELABEL(i2c0)
#define AMG8833_ADDRESS 0x69

/* AMG8833 registers */
#define AMG8833_PCTL 0x00
#define AMG8833_RST  0x01
#define AMG8833_FPSC 0x02
#define AMG8833_PIXEL_START 0x80

/* Sensor and display dimensions */
#define SENSOR_WIDTH 8
#define SENSOR_HEIGHT 8
#define PIXEL_COUNT 64
#define DISPLAY_SIZE 16

/* Each temperature count represents 0.25 C */
#define THRESHOLD_QUARTERS 12

/* Display update interval */
#define UPDATE_INTERVAL_MS 2000

/* I2C controller */
static const struct device *i2c_dev =
    DEVICE_DT_GET(I2C_NODE);

/* Store temperatures in quarter-degree units */
static int16_t pixel_temperature[PIXEL_COUNT];

/* Raw data for one row: 8 pixels x 2 bytes */
static uint8_t row_buffer[16];

/* Write an AMG8833 register */
static int amg8833_write_register(uint8_t reg,
                                  uint8_t value)
{
    uint8_t data[2] = {reg, value};

    return i2c_write(i2c_dev,
                     data,
                     sizeof(data),
                     AMG8833_ADDRESS);
}

/* Read an AMG8833 register */

/* Read an AMG8833 register */
static int amg8833_read_register(uint8_t reg,
                                 uint8_t *value)
{
    return i2c_write_read(
        i2c_dev,
        AMG8833_ADDRESS,
        &reg,
        1,
        value,
        1
    );
}


/* Initialize the thermal sensor */
static int amg8833_init(void)
{
    int ret;
    uint8_t power_control;

    /* Check sensor communication */
    ret = amg8833_read_register(
        AMG8833_PCTL,
        &power_control
    );

    if (ret < 0) {
        printk("AMG8833 not responding: %d\n", ret);
        return ret;
    }

    printk("AMG8833 responded at 0x69\n");
    printk("Power register: 0x%02X\n",
           power_control);

    /* Enter normal operating mode */
    ret = amg8833_write_register(
        AMG8833_PCTL, 0x00
    );

    if (ret < 0) {
        return ret;
    }

    /* Initial reset */
    ret = amg8833_write_register(
        AMG8833_RST, 0x3F
    );

    if (ret < 0) {
        return ret;
    }

    /* Set sensor update rate to 10 FPS */
    ret = amg8833_write_register(
        AMG8833_FPSC, 0x00
    );

    if (ret < 0) {
        return ret;
    }

    /* Allow the sensor time to start */
    k_msleep(200);

    return 0;
}

/* Read all 64 thermal pixels */
static int amg8833_read_pixels(void)
{
    int ret;

    for (int row = 0; row < SENSOR_HEIGHT; row++) {

        /* Each row contains 16 register bytes */
        uint8_t start_register =
            AMG8833_PIXEL_START + (row * 16);


        ret = i2c_write_read(
            i2c_dev,
            AMG8833_ADDRESS,
            &start_register,
            1,
            row_buffer,
            sizeof(row_buffer)
        );


        if (ret < 0) {
            printk("Pixel row %d read failed: %d\n",
                   row, ret);
            return ret;
        }

        /* Convert raw bytes into temperature counts */
        for (int col = 0; col < SENSOR_WIDTH; col++) {

            int index = row * SENSOR_WIDTH + col;

            uint16_t raw_value =
                (uint16_t)row_buffer[col * 2] |
                ((uint16_t)row_buffer[col * 2 + 1] << 8);

            /* Pixel values use signed 12-bit format */
            int16_t temperature = raw_value & 0x0FFF;

            if (temperature & 0x0800) {
                temperature -= 0x1000;
            }

            pixel_temperature[index] = temperature;
        }
    }

    return 0;
}

/* Calculate average of all 64 pixel temperatures */
static int32_t calculate_scene_average(void)
{
    int32_t sum = 0;

    for (int i = 0; i < PIXEL_COUNT; i++) {
        sum += pixel_temperature[i];
    }

    return sum / PIXEL_COUNT;
}

/* Print temperature stored in quarter-degree units */
static void print_temperature(int32_t quarter_degrees)
{
    int32_t magnitude = quarter_degrees;

    if (magnitude < 0) {
        printk("-");
        magnitude = -magnitude;
    }

    printk("%ld.%02ld",
           (long)(magnitude / 4),
           (long)((magnitude % 4) * 25));
}

/* Print expanded 16x16 binary thermal frame */
static void display_thermal_frame(uint32_t frame_number)
{
    int32_t reference = calculate_scene_average();

    /* Three degrees = 12 quarter-degree counts */
    int32_t threshold = reference + THRESHOLD_QUARTERS;

    int active_pixels = 0;

    printk("\n================================\n");
    printk("AMG8833 Frame: %u\n", frame_number);

    printk("Scene Average: ");
    print_temperature(reference);
    printk(" C\n");

    printk("Threshold: ");
    print_temperature(threshold);
    printk(" C\n");

    printk("16x16 Binary Thermal Matrix:\n\n");

    /*
     * Expand each original 8x8 pixel into a 2x2 block.
     */
    for (int display_row = 0;
         display_row < DISPLAY_SIZE;
         display_row++) {

        char output_line[DISPLAY_SIZE + 1];

        int sensor_row = display_row / 2;

        for (int display_col = 0;
             display_col < DISPLAY_SIZE;
             display_col++) {

            int sensor_col = display_col / 2;

            int index =
                sensor_row * SENSOR_WIDTH + sensor_col;

            if (pixel_temperature[index] >= threshold) {
                output_line[display_col] = '1';
            } else {
                output_line[display_col] = '0';
            }
        }

        output_line[DISPLAY_SIZE] = '\0';

        printk("%s\n", output_line);
    }

    /* Count active physical pixels */
    for (int i = 0; i < PIXEL_COUNT; i++) {
        if (pixel_temperature[i] >= threshold) {
            active_pixels++;
        }
    }

    printk("\nActive physical pixels: %d / 64\n",
           active_pixels);

    printk("================================\n");
}

int main(void)
{
    int ret;
    uint32_t frame_number = 0;

    printk("\nAMG8833 Thermal Sensor - Zephyr RTOS\n");

    /* Verify I2C controller */
    if (!device_is_ready(i2c_dev)) {
        printk("ERROR: I2C0 not ready\n");
        return 0;
    }

    printk("I2C0 ready\n");

    /* Initialize AMG8833 */
    ret = amg8833_init();

    if (ret < 0) {
        printk("AMG8833 initialization failed\n");
        printk("Check VIN, GND, SCL, SDA and address\n");
        return 0;
    }

    printk("AMG8833 initialized successfully\n");

    while (1) {

        /* Read the 64-pixel frame */
        ret = amg8833_read_pixels();

        if (ret == 0) {
            frame_number++;

            /* Display expanded binary image */
            display_thermal_frame(frame_number);
        } else {
            printk("Thermal frame read failed: %d\n", ret);
        }

        k_msleep(UPDATE_INTERVAL_MS);
    }

    return 0;
}
