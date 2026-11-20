#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/video/video.h>
#include <zephyr/drivers/video.h>
#include <zephyr/drivers/i2c.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "camera_capture.h"

#define CAMERA_WIDTH          320
#define CAMERA_HEIGHT         240
#define CAMERA_FRAME_BYTES    (CAMERA_WIDTH * CAMERA_HEIGHT * 2U)
#define CAMERA_BUFFER_COUNT   2
#define CAMERA_BUFFER_ALIGN   64
#define CAMERA_TIMEOUT_MS     3000
#define CAMERA_AEC_WARMUP_MS  1500

static const struct device *const camera_device =
    DEVICE_DT_GET(DT_NODELABEL(lcd_cam_dvp));
static const struct device *const sensor_device =
    DEVICE_DT_GET(DT_NODELABEL(ov5640));
static const struct device *const i2c_device =
    DEVICE_DT_GET(DT_NODELABEL(i2c1));

/*
 * Persistent PSRAM video buffers allocated once and reused across captures
 * (matches CONFIG_VIDEO_BUFFER_POOL_NUM_MAX=2).
 */
static struct video_buffer *capture_buffers[CAMERA_BUFFER_COUNT] = {
    NULL, NULL
};
static size_t capture_buffer_capacity = 0;

static bool uart_dump_enabled = true;
static const uint8_t *last_rgb565 = NULL;
static size_t last_rgb565_size = 0;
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
    if (last_rgb565 == NULL || last_rgb565_size != CAMERA_FRAME_BYTES) {
        return -ENODATA;
    }
    *pixels = last_rgb565;
    *length = last_rgb565_size;
    return 0;
}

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

static int camera_write_register(
    uint16_t register_address,
    uint8_t register_value)
{
    uint8_t data[3] = {
        (uint8_t)(register_address >> 8),
        (uint8_t)(register_address & 0xFFU),
        register_value
    };

    return i2c_write(i2c_device, data, sizeof(data), 0x3C);
}

static void camera_drain_queues(void)
{
    struct video_buffer *stale = NULL;

    (void)video_driver_flush(camera_device, true);
    while (video_dequeue(camera_device, &stale, K_NO_WAIT) == 0) {
        /* Discard stale queue entries; buffers remain owned in capture_buffers[]. */
    }
}

static uint32_t fnv1a_32(const uint8_t *data, size_t length)
{
    uint32_t hash = 2166136261U;

    for (size_t i = 0; i < length; i++) {
        hash ^= data[i];
        hash *= 16777619U;
    }
    return hash;
}

int camera_capture_once(camera_capture_output_t output)
{
    struct video_format format = {
        .type = VIDEO_BUF_TYPE_OUTPUT,
        .pixelformat = VIDEO_PIX_FMT_RGB565,
        .width = CAMERA_WIDTH,
        .height = CAMERA_HEIGHT
    };
    struct video_frmival frame_interval = {
        .numerator = 1,
        .denominator = 30
    };
    struct video_buffer *captured = NULL;
    char message[128];
    int result;
    int stop_result;

    last_rgb565 = NULL;
    last_rgb565_size = 0;
    last_jpeg_workspace = NULL;
    last_jpeg_workspace_size = 0;

    if (!device_is_ready(camera_device) || !device_is_ready(sensor_device)) {
        output("[Capture] Camera or OV5640 device not ready.\n");
        return -ENODEV;
    }

    result = video_set_format(camera_device, &format);
    if (result != 0) {
        print_error(output, "Set video format", result);
        return result;
    }

    if (format.size != CAMERA_FRAME_BYTES) {
        output("[Capture] Unexpected frame size.\n");
        return -EINVAL;
    }

    result = video_set_frmival(sensor_device, &frame_interval);
    if (result != 0) {
        print_error(output, "Set frame rate", result);
        return result;
    }

    k_msleep(100);

    /* Ensure test pattern is disabled and RGB565 is big-endian (0x61). */
    result = camera_write_register(0x503D, 0x00);
    if (result != 0) {
        print_error(output, "Disable color bars", result);
        return result;
    }

    result = camera_write_register(0x4300, 0x61);
    if (result != 0) {
        print_error(output, "Set RGB565 byte order", result);
        return result;
    }

    k_msleep(50);

    /* Allocate the two PSRAM buffers once and reuse them across captures. */
    if (capture_buffers[0] == NULL || capture_buffers[1] == NULL) {
        for (int i = 0; i < CAMERA_BUFFER_COUNT; i++) {
            if (capture_buffers[i] == NULL) {
                capture_buffers[i] = video_buffer_aligned_alloc(
                    format.size,
                    CAMERA_BUFFER_ALIGN,
                    K_NO_WAIT
                );
                if (capture_buffers[i] == NULL) {
                    output("[Capture] Buffer allocation failed.\n");
                    return -ENOMEM;
                }
            }
        }
        capture_buffer_capacity = (size_t)format.size;
    } else if (capture_buffer_capacity < (size_t)format.size) {
        output("[Capture] Existing buffers smaller than requested format.\n");
        return -ENOMEM;
    }

    for (int i = 0; i < CAMERA_BUFFER_COUNT; i++) {
        capture_buffers[i]->type = VIDEO_BUF_TYPE_OUTPUT;
        capture_buffers[i]->bytesused = 0;
    }

    camera_drain_queues();

    /* Queue Buffer 0 for capture; keep Buffer 1 free for JPEG output. */
    result = video_enqueue(camera_device, capture_buffers[0]);
    if (result != 0) {
        print_error(output, "Enqueue video buffer", result);
        return result;
    }

    /* Sensor-only AEC/AGC warm-up before arming LCD-CAM DMA. */
    result = video_stream_start(sensor_device, VIDEO_BUF_TYPE_OUTPUT);
    if (result != 0) {
        print_error(output, "Start OV5640 warm-up", result);
        camera_drain_queues();
        return result;
    }

    k_msleep(CAMERA_AEC_WARMUP_MS);

    result = video_stream_start(camera_device, VIDEO_BUF_TYPE_OUTPUT);
    if (result != 0) {
        print_error(output, "Start video stream", result);
        (void)video_stream_stop(sensor_device, VIDEO_BUF_TYPE_OUTPUT);
        camera_drain_queues();
        return result;
    }

    result = video_dequeue(
        camera_device,
        &captured,
        K_MSEC(CAMERA_TIMEOUT_MS)
    );

    stop_result = video_stream_stop(camera_device, VIDEO_BUF_TYPE_OUTPUT);
    camera_drain_queues();

    if (stop_result != 0) {
        print_error(output, "Stop video stream", stop_result);
        return stop_result;
    }

    if (result != 0 || captured == NULL) {
        print_error(
            output,
            "Dequeue frame",
            result != 0 ? result : -EIO
        );
        return result != 0 ? result : -EIO;
    }

    if (captured->bytesused != CAMERA_FRAME_BYTES) {
        output("[Capture] Incomplete frame received.\n");
        return -EIO;
    }

    snprintf(
        message,
        sizeof(message),
        "[Capture] Frame OK: %u bytes, %u ms, Checksum: 0x%08X\n",
        (unsigned int)captured->bytesused,
        (unsigned int)captured->timestamp,
        (unsigned int)fnv1a_32(captured->buffer, captured->bytesused)
    );
    output(message);

    if (uart_dump_enabled) {
        output("FRAME_RGB565_BEGIN\n");

        for (size_t offset = 0; offset < CAMERA_FRAME_BYTES; offset += 32U) {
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
                    (unsigned int)captured->buffer[offset + j]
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

    last_rgb565 = captured->buffer;
    last_rgb565_size = captured->bytesused;

    struct video_buffer *workspace_buffer =
        (captured == capture_buffers[0]) ? capture_buffers[1] : capture_buffers[0];

    if (workspace_buffer == NULL || workspace_buffer->buffer == captured->buffer) {
        output("[Capture] No separate JPEG workspace buffer.\n");
        return -EIO;
    }

    last_jpeg_workspace = workspace_buffer->buffer;
    last_jpeg_workspace_size = (size_t)format.size;
    return 0;
}