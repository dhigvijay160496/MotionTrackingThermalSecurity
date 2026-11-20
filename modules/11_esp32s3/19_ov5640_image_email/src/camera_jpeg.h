#ifndef CAMERA_JPEG_H
#define CAMERA_JPEG_H

#include <stddef.h>
#include <stdint.h>

/* Encode 320x240 little-endian RGB565 into a caller-provided output buffer.
 * Input and output must NOT overlap. Returns -ENOSPC if output is too small.
 */
int camera_jpeg_encode_rgb565(const uint8_t *rgb565, size_t rgb565_length,
                              uint8_t *jpeg_output, size_t jpeg_capacity,
                              size_t *jpeg_length);

#endif
