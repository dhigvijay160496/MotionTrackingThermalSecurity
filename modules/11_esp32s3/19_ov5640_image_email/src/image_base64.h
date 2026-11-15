
#ifndef IMAGE_BASE64_H
#define IMAGE_BASE64_H

#include <stddef.h>
#include <stdbool.h>

/*
 * Callback used to deliver encoded data.
 *
 * Return 0 on success, or a negative
 * error code on failure.
 */
typedef int (*base64_output_callback_t)(
    const char *data,
    size_t length,
    void *context
);

size_t image_base64_encoded_size(void);

bool image_base64_selftest(void);

int image_base64_stream(
    base64_output_callback_t callback,
    void *context
);

#endif
