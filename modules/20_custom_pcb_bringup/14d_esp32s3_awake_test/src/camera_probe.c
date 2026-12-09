
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/video/video.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>

#include "camera_probe.h"

#define I2C_CAMERA_NODE DT_NODELABEL(i2c1)

/* OV5640 7-bit I2C address */
#define OV5640_I2C_ADDRESS 0x3C

#define OV5640_CHIP_ID_HIGH_REG 0x300A
#define OV5640_CHIP_ID_LOW_REG  0x300B

#define OV5640_EXPECTED_ID 0x5640

static const struct device *const camera_i2c =
    DEVICE_DT_GET(I2C_CAMERA_NODE);

/*
 * Read one 8-bit sensor register.
 *
 * The OV5640 uses 16-bit register addresses
 * and 8-bit register data.
 */
static int camera_read_register(
    uint16_t register_address,
    uint8_t *value)
{
    uint8_t address_bytes[2];

    address_bytes[0] =
        (uint8_t)(register_address >> 8);

    address_bytes[1] =
        (uint8_t)(register_address & 0xFF);

    return i2c_write_read(
        camera_i2c,
        OV5640_I2C_ADDRESS,
        address_bytes,
        sizeof(address_bytes),
        value,
        1
    );
}

/*
 * Read and validate the OV5640 chip ID.
 */
int camera_probe_id(camera_probe_output_t output)
{
    uint8_t id_high = 0;
    uint8_t id_low = 0;
    uint16_t chip_id;
    char message[100];
    int result;

    output("\n[Camera] Starting OV5640 I2C test.\n");

    if (!device_is_ready(camera_i2c)) {

        output("[Camera] I2C1 controller not ready.\n");
        return -ENODEV;
    }

    output("[Camera] I2C1 controller ready.\n");

    /* Read the high byte: register 0x300A */
    result = camera_read_register(
        OV5640_CHIP_ID_HIGH_REG,
        &id_high
    );

    if (result != 0) {

        snprintf(
            message,
            sizeof(message),
            "[Camera] Failed reading 0x300A: %d\n",
            result
        );

        output(message);
        return result;
    }

    /* Read the low byte: register 0x300B */
    result = camera_read_register(
        OV5640_CHIP_ID_LOW_REG,
        &id_low
    );

    if (result != 0) {

        snprintf(
            message,
            sizeof(message),
            "[Camera] Failed reading 0x300B: %d\n",
            result
        );

        output(message);
        return result;
    }

    /* Combine the two register values */
    chip_id =
        ((uint16_t)id_high << 8) |
        (uint16_t)id_low;

    snprintf(
        message,
        sizeof(message),
        "[Camera] Chip ID: 0x%04X\n",
        chip_id
    );

    output(message);

    if (chip_id == OV5640_EXPECTED_ID) {

        output(
            "[Camera] OV5640 identification PASSED.\n"
        );

        return 0;
    }

    output(
        "[Camera] OV5640 identification FAILED.\n"
    );

    return -ENODEV;
}


/*
 * Check the native OV5640 sensor driver
 * and ESP32-S3 DVP receiver driver.
 *
 * This function does not start image capture.
 */
int camera_probe_video(camera_probe_output_t output)
{
    const struct device *sensor =
        DEVICE_DT_GET(DT_NODELABEL(ov5640));

    const struct device *receiver =
        DEVICE_DT_GET(DT_NODELABEL(lcd_cam_dvp));

    struct video_format format = {0};
    char message[128];
    int result;

    output("\n[Camera] Checking native video devices...\n");

    /*
    * Diagnostic: inspect Zephyr's recorded
    * device initialization state.
    *
    * init_res is a positive errno value:
    *   0  = initialization successful
    *   5  = EIO
    *   19 = ENODEV
    */
    snprintf(
        message,
        sizeof(message),
        "[Camera] OV5640 init called: %u\n"
        "[Camera] OV5640 init error: %u\n",
        (unsigned int)sensor->state->initialized,
        (unsigned int)sensor->state->init_res
    );

    output(message);    

    /*
     * Verify that Zephyr initialized
     * the OV5640 sensor driver.
     */
    if (!device_is_ready(sensor)) {

        output("[Camera] OV5640 driver NOT READY.\n");
        return -ENODEV;
    }

    output("[Camera] OV5640 driver READY.\n");

    /*
     * Verify that Zephyr initialized
     * the ESP32-S3 DVP receiver driver.
     */
    if (!device_is_ready(receiver)) {

        output("[Camera] ESP32 DVP driver NOT READY.\n");
        return -ENODEV;
    }

    output("[Camera] ESP32 DVP driver READY.\n");

    /*
     * Query the current camera format.
     *
     * The OV5640 driver defaults to
     * 160 x 120 RGB565 in DVP mode.
     */
    format.type = VIDEO_BUF_TYPE_OUTPUT;

    result = video_get_format(
        receiver,
        &format
    );

    if (result != 0) {

        snprintf(
            message,
            sizeof(message),
            "[Camera] Get format failed: %d\n",
            result
        );

        output(message);
        return result;
    }

    snprintf(
        message,
        sizeof(message),
        "[Camera] Resolution: %u x %u\n",
        (unsigned int)format.width,
        (unsigned int)format.height
    );

    output(message);

    snprintf(
        message,
        sizeof(message),
        "[Camera] Pitch: %u bytes\n",
        (unsigned int)format.pitch
    );

    output(message);

    snprintf(
        message,
        sizeof(message),
        "[Camera] Frame size: %u bytes\n",
        (unsigned int)format.size
    );

    output(message);

    if (format.pixelformat == VIDEO_PIX_FMT_RGB565) {

        output("[Camera] Pixel format: RGB565\n");

    } else {

        snprintf(
            message,
            sizeof(message),
            "[Camera] Pixel format: 0x%08X\n",
            (unsigned int)format.pixelformat
        );

        output(message);
    }

    output("[Camera] Native video check PASSED.\n");

    return 0;
}
