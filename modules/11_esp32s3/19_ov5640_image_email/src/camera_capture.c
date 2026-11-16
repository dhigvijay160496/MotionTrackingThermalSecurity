
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/video/video.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/dma.h>
#include <soc/soc.h>
#include <soc/gpio_reg.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "camera_capture.h"

#define CAMERA_WIDTH          160
#define CAMERA_HEIGHT         120
#define CAMERA_BUFFER_COUNT   2
#define CAMERA_BUFFER_ALIGN   32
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
    if (last_rgb565 == NULL || last_rgb565_size != 38400U) {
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
 * Inspect DMA progress while the
 * camera stream is still active.
 *
 * This does not stop or reconfigure DMA.
 */
static void camera_print_dma_status(
    camera_capture_output_t output)
{
    const struct device *dma_device =
        DEVICE_DT_GET(
            DT_DMAS_CTLR_BY_NAME(
                DT_NODELABEL(lcd_cam),
                rx
            )
        );

    const uint32_t dma_channel =
        DT_DMAS_CELL_BY_NAME(
            DT_NODELABEL(lcd_cam),
            rx,
            channel
        );

    struct dma_status status = {0};

    char message[160];
    int result;

    if (!device_is_ready(dma_device)) {
        output("[Capture] DMA device not ready.\n");
        return;
    }

    result = dma_get_status(
        dma_device,
        dma_channel,
        &status
    );

    if (result != 0) {
        snprintf(
            message,
            sizeof(message),
            "[Capture] DMA status failed: %d\n",
            result
        );
        output(message);
        return;
    }

    snprintf(
        message,
        sizeof(message),
        "[Capture] DMA busy: %u\n"
        "[Capture] DMA read position: %u\n"
        "[Capture] DMA total copied: %u bytes\n",
        (unsigned int)status.busy,
        (unsigned int)status.read_position,
        (unsigned int)status.total_copied
    );

    output(message);
}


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
    }

    output("[Capture] Two DMA buffers allocated.\n");

    /*
     * Step 4: Enqueue both empty buffers.
     */
    for (int i = 0; i < CAMERA_BUFFER_COUNT; i++) {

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
     * Step 5: Start camera streaming.
     */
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
    

    result = video_dequeue(
        camera_device,
        &captured,
        K_MSEC(CAMERA_TIMEOUT_MS)
    );

    /*
    * Diagnostic: attempt to retrieve a second frame.
    *
    * The first frame might contain startup data.
    * The second DMA buffer contains nonzero bytes.
    */
    struct video_buffer *captured_second = NULL;
    int second_result = -1;

    if (result == 0 && captured != NULL) {

        output("[Capture] Requesting second frame...\n");

        second_result = video_dequeue(
            camera_device,
            &captured_second,
            K_MSEC(500)
        );
    }    

    /*
    * Check the DMA controller before
    * stopping the camera stream.
    *
    * This is particularly useful when
    * video_dequeue() times out.
    */
    output("\n[Capture] DMA progress diagnostic:\n");

    camera_print_dma_status(output);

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

        output("[Capture] Second frame received!\n");

        if (captured_second == buffers[0]) {

            output("[Capture] Second frame uses Buffer 0.\n");

        } else if (captured_second == buffers[1]) {

            output("[Capture] Second frame uses Buffer 1.\n");

        } else {

            output("[Capture] Second frame uses unknown buffer.\n");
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
        captured_second->bytesused == 38400U) {

        output("FRAME_RGB565_BEGIN\n");

        for (size_t offset = 0;
            offset < 38400U;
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
