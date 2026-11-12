
#ifndef IMAGE_DATA_H
#define IMAGE_DATA_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

extern const uint8_t stored_jpeg[];
extern const size_t stored_jpeg_size;

bool image_data_is_jpeg(void);

#endif
