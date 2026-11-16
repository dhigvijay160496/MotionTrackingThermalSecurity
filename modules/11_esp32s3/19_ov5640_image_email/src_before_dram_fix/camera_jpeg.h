#ifndef CAMERA_JPEG_H
#define CAMERA_JPEG_H

#include <stddef.h>
#include <stdint.h>

/* Encode a 160 x 120 RGB565 little-endian frame to baseline JPEG.
 * Output points to static memory retained until the next encoding call.
 * No JPG data is sent until the caller explicitly requests Gmail.
 */
int camera_jpeg_encode_rgb565(const uint8_t *rgb565, size_t rgb565_length,
                              const uint8_t **jpeg, size_t *jpeg_length);

#endif
