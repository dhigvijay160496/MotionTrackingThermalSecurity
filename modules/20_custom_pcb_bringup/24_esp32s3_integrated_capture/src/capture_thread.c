#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "camera_capture.h"
#include "camera_jpeg.h"
#include "capture_thread.h"
#include "diagnostic_led.h"
#include "pipeline_events.h"

/* Higher priority (smaller number) than the network thread (6), so the camera
 * DMA/stream gets the CPU first and Wi-Fi bring-up fills the gaps. */
#define CAPTURE_THREAD_STACK_SIZE 8192
#define CAPTURE_THREAD_PRIORITY   5

K_SEM_DEFINE(capture_start_sem, 0, 1);
K_SEM_DEFINE(capture_request_sem, 0, 1);

static capture_output_t output_callback;
static atomic_t capture_busy = ATOMIC_INIT(0);
static const uint8_t *jpeg_data;
static size_t jpeg_size;

static void capture_print(const char *message)
{
    if (output_callback != NULL) {
        output_callback(message);
    }
}

static void capture_note(const char *event)
{
    char message[96];

    snprintf(message, sizeof(message), "[DIAG %u ms] %s\n",
             (unsigned int)k_uptime_get_32(), event);
    capture_print(message);
}

static bool capture_and_encode(void)
{
    const uint8_t *raw_frame = NULL;
    size_t raw_length = 0;
    uint8_t *workspace = NULL;
    size_t capacity = 0;
    size_t length = 0;
    char message[96];
    int result;

    jpeg_data = NULL;
    jpeg_size = 0;

    diagnostic_led_set(DIAG_LED_CAPTURE);
    capture_note("CAPTURE_START");
    camera_capture_enable_uart_dump(false);

    result = camera_capture_once(capture_print);
    if (result != 0) {
        snprintf(message, sizeof(message),
                 "[Capture] Camera capture failed: %d\n", result);
        capture_print(message);
        return false;
    }
    if (camera_capture_get_last_rgb565(&raw_frame, &raw_length) != 0 ||
        camera_capture_get_jpeg_workspace(&workspace, &capacity) != 0) {
        capture_print("[Capture] Frame or JPEG workspace unavailable.\n");
        return false;
    }

    diagnostic_led_set(DIAG_LED_FRAME_READY);
    snprintf(message, sizeof(message), "CAPTURE_DONE RGB565_bytes=%u",
             (unsigned int)raw_length);
    capture_note(message);
    capture_note("JPEG_ENCODE_START");

    result = camera_jpeg_encode_rgb565(raw_frame, raw_length, workspace,
                                       capacity, &length);
    if (result != 0) {
        snprintf(message, sizeof(message),
                 "[Capture] JPEG encoding failed: %d\n", result);
        capture_print(message);
        return false;
    }

    snprintf(message, sizeof(message), "JPEG_DONE bytes=%u",
             (unsigned int)length);
    capture_note(message);
    jpeg_data = workspace;
    jpeg_size = length;
    return true;
}

static void capture_thread_entry(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    k_sem_take(&capture_start_sem, K_FOREVER);

    while (1) {
        k_sem_take(&capture_request_sem, K_FOREVER);
        bool success = capture_and_encode();
        /* Publish completion, then release ownership. Callers also check busy. */
        k_event_post(&pipeline_events, success ? EVENT_IMAGE_READY : EVENT_IMAGE_FAILED);
        atomic_set(&capture_busy, 0);
    }
}

K_THREAD_DEFINE(
    capture_thread_id,
    CAPTURE_THREAD_STACK_SIZE,
    capture_thread_entry,
    NULL,
    NULL,
    NULL,
    CAPTURE_THREAD_PRIORITY,
    0,
    0
);

void capture_thread_start(capture_output_t output)
{
    output_callback = output;
    k_sem_give(&capture_start_sem);
}

int capture_thread_request(void)
{
    if (!atomic_cas(&capture_busy, 0, 1)) {
        return -EBUSY;
    }
    k_event_clear(&pipeline_events, EVENT_IMAGE_READY | EVENT_IMAGE_FAILED);
    k_sem_give(&capture_request_sem);
    return 0;
}

int capture_thread_get_jpeg(const uint8_t **jpeg, size_t *length)
{
    if (jpeg == NULL || length == NULL) {
        return -EINVAL;
    }
    if (jpeg_data == NULL || jpeg_size == 0U) {
        return -ENODATA;
    }
    *jpeg = jpeg_data;
    *length = jpeg_size;
    return 0;
}

bool capture_thread_is_busy(void)
{
    return atomic_get(&capture_busy) != 0;
}
