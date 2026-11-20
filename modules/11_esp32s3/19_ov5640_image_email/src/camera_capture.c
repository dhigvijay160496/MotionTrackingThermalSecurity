
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/video/video.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/dma.h>
#include <zephyr/cache.h>
#include <soc/soc.h>
#include <soc/gpio_reg.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "camera_capture.h"

#define CAMERA_WIDTH          320
#define CAMERA_HEIGHT         240
#define CAMERA_BUFFER_COUNT   2
#define CAMERA_BUFFER_ALIGN   64
#define CAMERA_TIMEOUT_MS     3000

/*
 * The ESP32-S3 LCD-CAM DVP receiver.
 */
static const struct device *const camera_device =
    DEVICE_DT_GET(DT_NODELABEL(lcd_cam_dvp));

/*
 * This initial diagnostic performs only one
 * capture attempt per boot.
 *
 * We deliberately retain the allocated buffers
 * after the test, since the driver may still
 * hold internal references to them.
 */
static bool capture_attempted = false;
static bool uart_dump_enabled = true;
static const uint8_t *last_rgb565 = NULL;
static size_t last_rgb565_size = 0;
/* Non-source DMA buffer reused for JPEG output after streaming stops. */
static uint8_t *last_jpeg_workspace = NULL;
static size_t last_jpeg_workspace_size = 0;

void camera_capture_enable_uart_dump(bool enabled)
{
    uart_dump_enabled = enabled;
}

int camera_capture_get_last_rgb565(const uint8_t **pixels, size_t *length)
{
    if (pixels == NULL || length == NULL) {
        return -EINVAL;
    }
    if (last_rgb565 == NULL || last_rgb565_size != (size_t)(CAMERA_WIDTH * CAMERA_HEIGHT * 2U)) {
        return -ENODATA;
    }
    *pixels = last_rgb565;
    *length = last_rgb565_size;
    return 0;
}

/* Access to the other DMA buffer, once video_stream_stop() has returned. */
int camera_capture_get_jpeg_workspace(uint8_t **workspace, size_t *capacity)
{
    if (workspace == NULL || capacity == NULL) {
        return -EINVAL;
    }
    if (last_jpeg_workspace == NULL || last_jpeg_workspace_size == 0U) {
        return -ENODATA;
    }
    *workspace = last_jpeg_workspace;
    *capacity = last_jpeg_workspace_size;
    return 0;
}

/*
 * Print an error code with a descriptive label.
 */
static void print_error(
    camera_capture_output_t output,
    const char *operation,
    int error)
{
    char message[120];

    snprintf(
        message,
        sizeof(message),
        "[Capture] %s failed: %d\n",
        operation,
        error
    );

    output(message);
}


/*
 * Read an OV5640 register while video
 * streaming is active.
 *
 * This is a read-only diagnostic.
 */
static void camera_debug_register(
    camera_capture_output_t output,
    uint16_t register_address)
{
    const struct device *i2c_device =
        DEVICE_DT_GET(DT_NODELABEL(i2c1));

    uint8_t address[2];
    uint8_t value = 0;

    char message[100];
    int result;

    address[0] =
        (uint8_t)(register_address >> 8);

    address[1] =
        (uint8_t)(register_address & 0xFF);

    result = i2c_write_read(
        i2c_device,
        0x3C,
        address,
        sizeof(address),
        &value,
        sizeof(value)
    );

    if (result == 0) {

        snprintf(
            message,
            sizeof(message),
            "[Capture] Register 0x%04X = 0x%02X\n",
            register_address,
            value
        );

    } else {

        snprintf(
            message,
            sizeof(message),
            "[Capture] Register 0x%04X read failed: %d\n",
            register_address,
            result
        );
    }

    output(message);
}


/*
 * Write one OV5640 register over I2C.
 */
static int camera_write_register(
    uint16_t register_address,
    uint8_t register_value)
{
    const struct device *i2c_device =
        DEVICE_DT_GET(DT_NODELABEL(i2c1));

    uint8_t data[3];

    data[0] = (uint8_t)(register_address >> 8);
    data[1] = (uint8_t)(register_address & 0xFF);
    data[2] = register_value;

    return i2c_write(
        i2c_device,
        data,
        sizeof(data),
        0x3C
    );
}



/*
 * Inspect DMA progress while the
 * camera stream is still active.
 *
 * This does not stop or reconfigure DMA.
 */
/* Original dma_get_status frame count diagnostic removed:
 * circular GDMA descriptors do not represent a whole-frame byte count. */



/*
 * Examine the memory of one video buffer.
 *
 * Call this only AFTER the camera stream
 * and DMA transfer have been stopped.
 *
 * We originally filled each buffer with 0xA5.
 * The function counts how much memory changed.
 */
static void camera_inspect_buffer(
    camera_capture_output_t output,
    struct video_buffer *buffer,
    int buffer_number,
    size_t buffer_size)
{
    char message[160];

    size_t changed_bytes = 0;
    size_t unchanged_bytes = 0;
    size_t zero_bytes = 0;

    if (buffer == NULL || buffer->buffer == NULL) {
        output("[Capture] Buffer pointer invalid.\n");
        return;
    }

    /*
     * Examine every byte in the buffer.
     */
    for (size_t i = 0; i < buffer_size; i++) {

        uint8_t value = buffer->buffer[i];

        if (value == 0xA5) {
            unchanged_bytes++;
        } else {
            changed_bytes++;
        }

        if (value == 0x00) {
            zero_bytes++;
        }
    }


    /*
    * QVGA diagnostic:
    *
    * Count consecutive 0xA5 bytes at the
    * END of the captured frame buffer.
    *
    * The buffer was initialized with 0xA5
    * before camera DMA started.
    */
    size_t trailing_a5 = 0;

    while (trailing_a5 < buffer_size) {

        size_t index =
            buffer_size - 1U - trailing_a5;

        if (buffer->buffer[index] != 0xA5) {
            break;
        }

        trailing_a5++;
    }

    snprintf(
        message,
        sizeof(message),
        "[Capture] Trailing 0xA5 bytes: %u\n",
        (unsigned int)trailing_a5
    );

    output(message);

    snprintf(
        message,
        sizeof(message),
        "[Capture] Last non-A5 position: %u\n",
        (unsigned int)(buffer_size - trailing_a5)
    );

    output(message);


    snprintf(
        message,
        sizeof(message),
        "\n[Capture] Buffer %d memory inspection:\n"
        "[Capture] Changed bytes: %u\n"
        "[Capture] 0xA5 bytes: %u\n"
        "[Capture] Zero bytes: %u\n",
        buffer_number,
        (unsigned int)changed_bytes,
        (unsigned int)unchanged_bytes,
        (unsigned int)zero_bytes
    );

    output(message);

    /*
     * Print the first eight bytes.
     */
    output("[Capture] First 8 bytes: ");

    for (size_t i = 0;
         i < 8 && i < buffer_size;
         i++) {

        snprintf(
            message,
            sizeof(message),
            "%02X ",
            (unsigned int)buffer->buffer[i]
        );

        output(message);
    }

    output("\n");

    /*
     * Print the last eight bytes.
     */
    output("[Capture] Last 8 bytes: ");

    size_t start = 0;

    if (buffer_size > 8) {
        start = buffer_size - 8;
    }

    for (size_t i = start;
         i < buffer_size;
         i++) {

        snprintf(
            message,
            sizeof(message),
            "%02X ",
            (unsigned int)buffer->buffer[i]
        );

        output(message);
    }

    output("\n");
}


/*
 * Sample ESP32-S3 GPIO input levels while
 * the OV5640 camera is actively streaming.
 *
 * No GPIO reconfiguration is performed.
 * This preserves the LCD-CAM pin assignments.
 */
static void camera_sample_dvp_pins(
    camera_capture_output_t output)
{
    const char *signal_names[11] = {
        "VSYNC", "HREF", "PCLK",
        "D2", "D3", "D4", "D5",
        "D6", "D7", "D8", "D9"
    };

    uint32_t high_counts[11] = {0};
    uint32_t edge_counts[11] = {0};

    const int sample_count = 50000;

    uint32_t previous;
    uint32_t current;
    uint32_t changed;

    char message[140];


    /*
    * Track the 8-bit DVP bus while
    * VSYNC and HREF are active.
    */
    uint8_t observed_values[256] = {0};
    uint8_t first_values[16] = {0};

    uint32_t valid_samples = 0;
    uint32_t nonzero_samples = 0;
    uint32_t unique_values = 0;

    int first_value_count = 0;


    output(
        "\n[DVP] Sampling GPIO7-GPIO17...\n"
    );

    previous = REG_READ(GPIO_IN_REG);

    /*
     * Sample approximately every 5 us,
     * plus the execution time of the loop.
     *
     * We do not print anything during
     * sampling because UART output is slow.
     */
    for (int sample = 0;
         sample < sample_count;
         sample++) {

        current = REG_READ(GPIO_IN_REG);


        /*
        * The observed OV5640 polarity setting
        * is 0x4740 = 0x23.
        *
        * Check samples when both VSYNC
        * and HREF are high.
        */
        if ((current & (1U << 7)) != 0U &&
            (current & (1U << 8)) != 0U) {

            /*
            * GPIO10 = data bit 0
            * GPIO11 = data bit 1
            * ...
            * GPIO17 = data bit 7
            */
            uint8_t camera_byte =
                (uint8_t)((current >> 10) & 0xFFU);

            valid_samples++;

            if (camera_byte != 0U) {
                nonzero_samples++;
            }

            if (observed_values[camera_byte] == 0U) {
                observed_values[camera_byte] = 1U;
                unique_values++;
            }

            if (first_value_count < 16) {
                first_values[first_value_count] = camera_byte;
                first_value_count++;
            }
        }


        changed = previous ^ current;

        for (int i = 0; i < 11; i++) {

            int gpio = 7 + i;

            uint32_t mask = 1U << gpio;

            if ((current & mask) != 0U) {
                high_counts[i]++;
            }

            if ((changed & mask) != 0U) {
                edge_counts[i]++;
            }
        }

        previous = current;

        k_busy_wait(5);
    }

    /*
     * Print the results only after
     * sampling has finished.
     */
    for (int i = 0; i < 11; i++) {

        snprintf(
            message,
            sizeof(message),
            "[DVP] GPIO%-2d %-5s HIGH=%5u "
            "EDGES=%5u\n",
            7 + i,
            signal_names[i],
            (unsigned int)high_counts[i],
            (unsigned int)edge_counts[i]
        );

        output(message);
    }

    output("[DVP] Sampling complete.\n");


    /*
    * Report the data bytes observed
    * directly through the GPIO inputs.
    */
    snprintf(
        message,
        sizeof(message),
        "\n[DVP] Active-window samples: %u\n"
        "[DVP] Nonzero data samples: %u\n"
        "[DVP] Unique data values: %u\n",
        (unsigned int)valid_samples,
        (unsigned int)nonzero_samples,
        (unsigned int)unique_values
    );

    output(message);

    output("[DVP] First 16 sampled bytes: ");

    for (int i = 0; i < first_value_count; i++) {

        snprintf(
            message,
            sizeof(message),
            "%02X ",
            (unsigned int)first_values[i]
        );

        output(message);
    }

    output("\n");

    
}


/*
 * Capture one frame from the physical OV5640.
 *
 * This is separate from the stored-JPEG
 * camera thread used by our Gmail pipeline.
 */
int camera_capture_once(camera_capture_output_t output)
{
    struct video_format format = {
        .type = VIDEO_BUF_TYPE_OUTPUT,
        .pixelformat = VIDEO_PIX_FMT_RGB565,
        .width = CAMERA_WIDTH,
        .height = CAMERA_HEIGHT
    };

    struct video_buffer *buffers[CAMERA_BUFFER_COUNT] = {
        NULL, NULL
    };

    struct video_buffer *captured = NULL;

    char message[160];

    uint32_t checksum = 2166136261U;
    size_t zero_count = 0;
    size_t unchanged_count = 0;

    int result;
    int stop_result;

    if (capture_attempted) {
        output(
            "\n[Capture] Already attempted this boot.\n"
            "[Capture] Reset the board to repeat.\n"
        );

        return -EALREADY;
    }

    capture_attempted = true;
    last_rgb565 = NULL;
    last_rgb565_size = 0;

    output(
        "\n[Capture] Starting real OV5640 capture test.\n"
    );

    /*
     * Step 1: Verify the camera device.
     */
    if (!device_is_ready(camera_device)) {

        output("[Capture] DVP device not ready.\n");
        return -ENODEV;
    }

    output("[Capture] DVP device ready.\n");

    /*
    * Do not attempt capture if the native
    * sensor driver failed its boot initialization.
    */
    const struct device *sensor =
        DEVICE_DT_GET(DT_NODELABEL(ov5640));

    if (!device_is_ready(sensor)) {

        output(
            "[Capture] OV5640 driver is NOT READY.\n"
            "[Capture] Skipping DMA capture.\n"
        );

        return -ENODEV;
    }    

    /*
     * Step 2: Configure RGB565 at 160x120.
     *
     * Calling video_set_format() is important:
     * it also initializes the receiver driver's
     * cached format information used by DMA.
     */
    result = video_set_format(
        camera_device,
        &format
    );

    if (result != 0) {

        print_error(
            output,
            "Set video format",
            result
        );

        return result;
    }

    if (format.size == 0U) {

        output("[Capture] Invalid frame size.\n");
        return -EINVAL;
    }


    /*
    * Project 19:
    * QVGA frame-rate experiment.
    *
    * Default: 30 FPS
    * Test:    15 FPS
    *
    * We want to check whether a slower
    * camera output improves DMA capture.
    */
    struct video_frmival test_interval = {
        .numerator = 1,
        .denominator = 30
    };

    result = video_set_frmival(
        sensor,
        &test_interval
    );

    if (result != 0) {

        print_error(
            output,
            "Set camera frame rate",
            result
        );

        return result;
    }

    snprintf(
        message,
        sizeof(message),
        "[DVP] Selected frame rate: %u FPS\n",
        (unsigned int)(
            test_interval.denominator /
            test_interval.numerator
        )
    );

    output(message);


    snprintf(
        message,
        sizeof(message),
        "[Capture] Format: %u x %u RGB565\n"
        "[Capture] Pitch: %u bytes\n"
        "[Capture] Buffer size: %u bytes\n",
        (unsigned int)format.width,
        (unsigned int)format.height,
        (unsigned int)format.pitch,
        (unsigned int)format.size
    );

    output(message);

    /*
     * Allow the sensor to settle after
     * applying the video format.
     */
    k_msleep(100);


    /*
    * Diagnostic: enable the OV5640 internal
    * color-bar test pattern.
    *
    * Register 0x503D = 0x80:
    * Bit 7 enables the test pattern.
    *
    * This setting is volatile and will be
    * reset when the camera is reset.
    */
    const struct device *camera_bus =
        DEVICE_DT_GET(DT_NODELABEL(i2c1));

    uint8_t test_pattern_command[3] = {
        0x50,    /* Register address high byte */
        0x3D,    /* Register address low byte  */
        0x00     /* Disable color-bar pattern */
    };

    output("[Capture] Disabling OV5640 color bars...\n");

    result = i2c_write(
        camera_bus,
        test_pattern_command,
        sizeof(test_pattern_command),
        0x3C
    );

    if (result != 0) {

        print_error(
            output,
            "Enable camera test pattern",
            result
        );

        return result;
    }

    /*
    * Read the register back to confirm
    * that the setting was accepted.
    *
    * This helper already exists from
    * our previous diagnostic.
    */
    camera_debug_register(output, 0x503D);

    k_msleep(50);


    /*
     * Step 3: Allocate two aligned
     * buffers from Zephyr's video pool.
     */
    for (int i = 0; i < CAMERA_BUFFER_COUNT; i++) {

        buffers[i] = video_buffer_aligned_alloc(
            format.size,
            CAMERA_BUFFER_ALIGN,
            K_NO_WAIT
        );

        if (buffers[i] == NULL) {

            output(
                "[Capture] Buffer allocation failed.\n"
            );

            return -ENOMEM;
        }

        buffers[i]->type = VIDEO_BUF_TYPE_OUTPUT;

        /*
         * Fill with a recognizable pattern.
         * Captured DMA data should overwrite it.
         */
        memset(
            buffers[i]->buffer,
            0xA5,
            format.size
        );
        /*
        * Write the initialization pattern to
        * physical PSRAM and invalidate the
        * CPU's cached copy before DMA writes.
        */
        result = sys_cache_data_flush_and_invd_range(
            buffers[i]->buffer,
            (size_t)format.size
        );

        if (result != 0) {

            print_error(
                output,
                "Prepare PSRAM cache",
                result
            );

            return result;
        }
        
    }

    output("[Capture] Two DMA buffers allocated.\n");

    /*
    * Step 4: Queue only Buffer 0 for camera DMA.
    *
    * Buffer 1 remains allocated but is not
    * connected to the active DMA transfer.
    *
    * After capture, Buffer 1 can be reused
    * as the JPEG encoder workspace.
    */
    for (int i = 0; i < 1; i++) {

        result = video_enqueue(
            camera_device,
            buffers[i]
        );

        if (result != 0) {

            print_error(
                output,
                "Enqueue video buffer",
                result
            );

            return result;
        }
    }

    output("[Capture] Buffers queued.\n");


    /*
    * Project 19: Automatic exposure warm-up.
    *
    * Start only the OV5640 sensor.
    *
    * At this point:
    * - The sensor format is configured.
    * - The DMA buffers are queued.
    * - The ESP32-S3 camera DMA is NOT running.
    *
    * Allow the OV5640's AEC and AGC
    * to adjust before actual frame capture.
    */
    /*
    * Use the same RGB565 byte order as ESP-IDF.
    * Change only register 0x4300 in this test.
    */
    result = camera_write_register(0x4300, 0x61);

    if (result != 0) {
        print_error(output, "Set RGB565 byte order", result);
        return result;
    }

    camera_debug_register(output, 0x4300);

    output("\n[AEC] Starting sensor-only warm-up...\n");

    result = video_stream_start(
        sensor,
        VIDEO_BUF_TYPE_OUTPUT
    );

    if (result != 0) {

        print_error(
            output,
            "Start OV5640 warm-up",
            result
        );

        return result;
    }

    /*
    * Give the sensor 1.5 seconds
    * to adjust exposure and gain.
    */
    k_msleep(1500);

    /*
    * Read exposure settings before
    * starting the ESP32-S3 DMA.
    */
    output("\n[AEC] After 1500 ms warm-up:\n");

    camera_debug_register(output, 0x3503);

    camera_debug_register(output, 0x3500);
    camera_debug_register(output, 0x3501);
    camera_debug_register(output, 0x3502);

    camera_debug_register(output, 0x350A);
    camera_debug_register(output, 0x350B);


    /*
    * Project 19:
    * Inspect OV5640 DVP synchronization.
    *
    * These are read-only operations.
    * Camera DMA has not started yet.
    */
    output("\n[DVP] Sensor timing configuration:\n");
    /* Compare against working ESP-IDF RGB565 settings. */

    /* Sensor clock and PLL */
    camera_debug_register(output, 0x3034);
    camera_debug_register(output, 0x3035);
    camera_debug_register(output, 0x3036);
    camera_debug_register(output, 0x3037);
    camera_debug_register(output, 0x3108);

    /* Horizontal and vertical timing */
    camera_debug_register(output, 0x380C);
    camera_debug_register(output, 0x380D);
    camera_debug_register(output, 0x380E);
    camera_debug_register(output, 0x380F);

    /* RGB565 format and ISP output */
    camera_debug_register(output, 0x4300);
    camera_debug_register(output, 0x501F);
    

    /* VSYNC operating mode */
    camera_debug_register(output, 0x471D);

    /* VSYNC pulse width settings */
    camera_debug_register(output, 0x4709);
    camera_debug_register(output, 0x470A);
    camera_debug_register(output, 0x470B);

    /* PCLK, HREF and VSYNC polarity */
    camera_debug_register(output, 0x4740);

    /* Output image width */
    camera_debug_register(output, 0x3808);
    camera_debug_register(output, 0x3809);

    /* Output image height */
    camera_debug_register(output, 0x380A);
    camera_debug_register(output, 0x380B);


    output("[AEC] Warm-up completed.\n");

    /*
    * Keep the sensor streaming.
    *
    * The following existing call starts
    * the LCD-CAM/DMA capture.
    *
    * The receiver driver also issues the
    * sensor start command, which should
    * simply keep the sensor powered up.
    */

    /*
    * Project 19:
    * Synchronize the start of DMA capture.
    *
    * GPIO7 is the physical OV5640 VSYNC pin.
    *
    * Wait until VSYNC goes LOW and then HIGH.
    * This detects a complete VSYNC pulse.
    *
    * The OV5640 is already streaming because
    * the exposure warm-up has finished.
    */



    /*
     * Synchronisation now belongs entirely to the ESP32 LCD-CAM driver.
     * The driver discards startup pixels, aligns to LCD-CAM VSYNC, and
     * validates all ten DMA blocks before it releases the video buffer.
     * Do not poll GPIO7 here; the physical VSYNC remains routed by pinctrl.
     */
    output("[DVP] Using LCD-CAM VSYNC interrupt synchronisation.\n");

    result = video_stream_start(
        camera_device,
        VIDEO_BUF_TYPE_OUTPUT
    );

    if (result != 0) {

        print_error(
            output,
            "Start video stream",
            result
        );

        return result;
    }

    output("[Capture] Video streaming started.\n");

#if 0
    /*
    * Check OV5640 exposure settings
    * immediately after streaming starts.
    */
    output("\n[AEC] Initial exposure settings:\n");

    camera_debug_register(output, 0x3503);

    camera_debug_register(output, 0x3500);
    camera_debug_register(output, 0x3501);
    camera_debug_register(output, 0x3502);

    camera_debug_register(output, 0x350A);
    camera_debug_register(output, 0x350B);

    /*
    * Preserve existing camera diagnostics.
    */
    camera_debug_register(output, 0x3008);
    camera_debug_register(output, 0x4740);

    /*
    * Sample camera GPIO activity.
    */
    camera_sample_dvp_pins(output);

    /*
    * Read exposure and gain again.
    *
    * The sensor has been streaming while
    * the GPIO sampling test was running.
    *
    * Compare these readings against
    * the initial readings above.
    */
    output("\n[AEC] Later exposure settings:\n");

    camera_debug_register(output, 0x3503);

    camera_debug_register(output, 0x3500);
    camera_debug_register(output, 0x3501);
    camera_debug_register(output, 0x3502);

    camera_debug_register(output, 0x350A);
    camera_debug_register(output, 0x350B);
    
#endif
    result = video_dequeue(
        camera_device,
        &captured,
        K_MSEC(CAMERA_TIMEOUT_MS)
    );

    /*
    * Single-frame capture mode.
    *
    * We requested only one DMA frame.
    * Use that completed frame directly.
    *
    * Keep the old variable names temporarily
    * so the existing inspection and JPEG
    * workspace code can still run.
    */
    struct video_buffer *captured_second = captured;

    int second_result =
        (result == 0 && captured != NULL) ? 0 : -EIO;

    if (second_result == 0) {

        output(
            "[Capture] Single frame received.\n"
        );
    }   

    /*
    * Check the DMA controller before
    * stopping the camera stream.
    *
    * This is particularly useful when
    * video_dequeue() times out.
    */
    output("\n[Capture] GDMA uses circular staging descriptors.\n");
    output("[Capture] Frame byte count is validated by video driver.\n");

    /*
    * Stop streaming after the diagnostic.
    */
    stop_result = video_stream_stop(
        camera_device,
        VIDEO_BUF_TYPE_OUTPUT
    );

    if (stop_result != 0) {

        print_error(
            output,
            "Stop video stream",
            stop_result
        );

        return stop_result;
    }

    output("[Capture] Video streaming stopped.\n");
    /*
     * The new driver copies from internal DMA staging RAM into PSRAM
     * using the CPU. CPU cache contains the authoritative written data.
     * Invalidating the PSRAM destination here can DISCARD unflushed data.
     */
    output("[Capture] PSRAM contains CPU-copied frame data.\n");

    /*
    * DMA has now been stopped.
    *
    * Examine both buffers even if video_dequeue()
    * timed out and returned no completed frame.
    */
    output("\n[Capture] Inspecting DMA buffer memory...\n");

    for (int i = 0; i < CAMERA_BUFFER_COUNT; i++) {

        camera_inspect_buffer(
            output,
            buffers[i],
            i,
            (size_t)format.size
        );
    }    

    /*
    * Inspect the second completed frame,
    * if the driver supplied one.
    */
    if (second_result == 0 && captured_second != NULL) {

        output("[Capture] Validated frame available.\n");

        if (captured_second == buffers[0]) {

            output("[Capture] Frame uses Buffer 0.\n");

        } else if (captured_second == buffers[1]) {

            output("[Capture] Frame uses Buffer 1.\n");

        } else {

            output("[Capture] Frame uses unknown buffer.\n");
        }

        camera_inspect_buffer(
            output,
            captured_second,
            2,
            (size_t)format.size
        );


        /*
        * Detailed inspection of the second frame.
        *
        * Count specific byte values to determine
        * whether the color-bar pattern is present.
        */
        size_t frame_length = captured_second->bytesused;

        if (frame_length > (size_t)format.size) {
            frame_length = (size_t)format.size;
        }

        size_t count_zero = 0;
        size_t count_20 = 0;
        size_t count_ff = 0;
        size_t count_a5 = 0;
        size_t count_other = 0;

        for (size_t i = 0; i < frame_length; i++) {

            uint8_t value = captured_second->buffer[i];

            if (value == 0x00) {
                count_zero++;
            } else if (value == 0x20) {
                count_20++;
            } else if (value == 0xFF) {
                count_ff++;
            } else if (value == 0xA5) {
                count_a5++;
            } else {
                count_other++;
            }
        }

        snprintf(
            message,
            sizeof(message),
            "\n[Capture] Second frame byte analysis:\n"
            "[Capture] Reported bytes: %u\n"
            "[Capture] 0x00: %u\n"
            "[Capture] 0x20: %u\n"
            "[Capture] 0xFF: %u\n"
            "[Capture] 0xA5: %u\n"
            "[Capture] Other values: %u\n",
            (unsigned int)captured_second->bytesused,
            (unsigned int)count_zero,
            (unsigned int)count_20,
            (unsigned int)count_ff,
            (unsigned int)count_a5,
            (unsigned int)count_other
        );

        output(message);

        /*
        * Inspect data from several rows,
        * instead of only the start and end.
        */
        const int rows_to_check[5] = {
            0, 20, 40, 60, 100
        };

        for (int row = 0; row < 5; row++) {

            size_t offset =
                (size_t)rows_to_check[row] *
                (size_t)format.pitch;

            snprintf(
                message,
                sizeof(message),
                "[Capture] Row %d first 16 bytes: ",
                rows_to_check[row]
            );

            output(message);

            for (size_t j = 0; j < 16; j++) {

                if (offset + j >= frame_length) {
                    break;
                }

                snprintf(
                    message,
                    sizeof(message),
                    "%02X ",
                    (unsigned int)
                        captured_second->buffer[offset + j]
                );

                output(message);
            }

            output("\n");
        }


    } else {

        snprintf(
            message,
            sizeof(message),
            "[Capture] Second dequeue unavailable: %d\n",
            second_result
        );

        output(message);
    }    

    if (result != 0 || captured == NULL) {

        print_error(
            output,
            "Dequeue captured frame",
            result != 0 ? result : -EIO
        );

        output(
            "[Capture] No completed frame received.\n"
        );

        return result != 0 ? result : -EIO;
    }

    /*
     * Verify that the reported number of bytes
     * does not exceed the allocated buffer.
     */
    if (captured->bytesused == 0U ||
        captured->bytesused > format.size) {

        output(
            "[Capture] Invalid captured frame length.\n"
        );

        return -EIO;
    }

    /*
     * Step 7: Inspect the actual image bytes.
     *
     * Compute a simple FNV-1a checksum and
     * count zero and unchanged bytes.
     */
    for (size_t i = 0; i < captured->bytesused; i++) {

        uint8_t value = captured->buffer[i];

        checksum ^= value;
        checksum *= 16777619U;

        if (value == 0x00) {
            zero_count++;
        }

        if (value == 0xA5) {
            unchanged_count++;
        }
    }

    snprintf(
        message,
        sizeof(message),
        "\n[Capture] Frame received!\n"
        "[Capture] Bytes: %u\n"
        "[Capture] Timestamp: %u ms\n"
        "[Capture] Checksum: 0x%08X\n",
        (unsigned int)captured->bytesused,
        (unsigned int)captured->timestamp,
        (unsigned int)checksum
    );

    output(message);

    snprintf(
        message,
        sizeof(message),
        "[Capture] Zero bytes: %u\n"
        "[Capture] 0xA5 bytes: %u\n",
        (unsigned int)zero_count,
        (unsigned int)unchanged_count
    );

    output(message);

    /*
     * Show the beginning of the image data.
     */
    output("[Capture] First 16 bytes: ");

    for (size_t i = 0;
         i < 16 && i < captured->bytesused;
         i++) {

        snprintf(
            message,
            sizeof(message),
            "%02X ",
            captured->buffer[i]
        );

        output(message);
    }

    output("\n");

    /*
     * A completed buffer confirms that DMA
     * delivered data. We will separately
     * verify that the image is visually valid.
     */
    output(
        "[Capture] DMA frame transfer completed.\n"
    );

    /*
    * Export the second completed frame to UART.
    *
    * This runs after video_stream_stop(),
    * so DMA is no longer writing to the buffer.
    */
    if (uart_dump_enabled &&
        second_result == 0 &&
        captured_second != NULL &&
        captured_second->bytesused == 153600U) {

        output("FRAME_RGB565_BEGIN\n");

        for (size_t offset = 0;
            offset < 153600U;
            offset += 32U) {

            char dump_line[88];

            int used = snprintf(
                dump_line,
                sizeof(dump_line),
                "RGB565 %05u ",
                (unsigned int)offset
            );

            for (size_t j = 0; j < 32U; j++) {

                used += snprintf(
                    dump_line + used,
                    sizeof(dump_line) - (size_t)used,
                    "%02X",
                    (unsigned int)
                        captured_second->buffer[offset + j]
                );
            }

            dump_line[used] = '\n';
            dump_line[used + 1] = '\0';

            output(dump_line);

            /* UART_EXPORT_YIELD: prevent a long busy UART dump from starving threads. */

            if (((offset / 32U) % 64U) == 63U) {

                k_sleep(K_MSEC(1));

            }
        }

        output("FRAME_RGB565_END\n");
    }

    /* Only a completed full second frame is accepted for Gmail. */
    if (second_result != 0 || captured_second == NULL ||
        captured_second->bytesused != (size_t)format.size) {
        output("[Capture] No complete second frame for Gmail.\n");
        return -EIO;
    }

    last_rgb565 = captured_second->buffer;
    last_rgb565_size = captured_second->bytesused;

    /* Both DMA buffers have completed and streaming is stopped.
     * Keep the second frame intact and reuse the OTHER frame for JPEG.
     * No additional 64-KB JPEG BSS array is needed.
     */
    struct video_buffer *workspace_buffer = buffers[0];
    if (workspace_buffer == captured_second) {
        workspace_buffer = buffers[1];
    }
    if (workspace_buffer == NULL ||
        workspace_buffer->buffer == captured_second->buffer) {
        output("[Capture] No separate JPEG workspace buffer.\n");
        return -EIO;
    }
    last_jpeg_workspace = workspace_buffer->buffer;
    last_jpeg_workspace_size = (size_t)format.size;
    return 0;
}
