#ifndef CAMERA_CAPTURE_H
#define CAMERA_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*camera_capture_output_t)(const char *message);

/* Capture one real RGB565 frame. Buffers are reused; repeated capture needs board validation. */
int camera_capture_once(camera_capture_output_t output);

/* Retrieve the validated second captured DMA buffer after capture succeeds. */
int camera_capture_get_last_rgb565(const uint8_t **pixels, size_t *length);

/* Get the other completed DMA frame buffer to reuse as JPEG output space.
 * Valid only after capture succeeds; capacity is 38400 bytes.
 */
int camera_capture_get_jpeg_workspace(uint8_t **workspace, size_t *capacity);

/* Disable the 1,200-line UART image dump when emailing a photograph. */
void camera_capture_enable_uart_dump(bool enabled);

#endif