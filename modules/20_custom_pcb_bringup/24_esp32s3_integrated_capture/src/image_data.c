
#include "image_data.h"

const uint8_t stored_jpeg[] = {
#include "test_jpeg.inc"
};

const size_t stored_jpeg_size = sizeof(stored_jpeg);

bool image_data_is_jpeg(void)
{
    if (stored_jpeg_size < 4) {
        return false;
    }

    if (stored_jpeg[0] != 0xFF ||
        stored_jpeg[1] != 0xD8) {
        return false;
    }

    if (stored_jpeg[stored_jpeg_size - 2] != 0xFF ||
        stored_jpeg[stored_jpeg_size - 1] != 0xD9) {
        return false;
    }

    return true;
}
