#ifndef CAMERA_CAPTURE_H
#define CAMERA_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*camera_capture_output_t)(const char *message);

/* Capture one real RGB565 frame. Current diagnostic captures once per boot. */
int camera_capture_once(camera_capture_output_t output);

/* Retrieve the validated second captured DMA buffer after capture succeeds. */
int camera_capture_get_last_rgb565(const uint8_t **pixels, size_t *length);

/* Disable the 1,200-line UART image dump when emailing a photograph. */
void camera_capture_enable_uart_dump(bool enabled);

#endif