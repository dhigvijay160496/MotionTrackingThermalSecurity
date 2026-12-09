
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>

#include "image_data.h"
#include "image_base64.h"

#define BASE64_BUFFER_SIZE 1024

/* Standard Base64 character table */
static const char base64_table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "abcdefghijklmnopqrstuvwxyz"
    "0123456789+/";

/* ---------------------------------------------------
 * Function: encode_group
 *
 * Convert 1, 2, or 3 bytes into 4 Base64 characters.
 *
 * Example:
 * "Man" becomes "TWFu"
 * --------------------------------------------------- */
static void encode_group(
    const uint8_t *input,
    size_t input_length,
    char output[4])
{
    uint32_t value = 0;

    value = ((uint32_t)input[0] << 16);

    if (input_length >= 2) {
        value |= ((uint32_t)input[1] << 8);
    }

    if (input_length == 3) {
        value |= input[2];
    }

    output[0] = base64_table[
        (value >> 18) & 0x3F
    ];

    output[1] = base64_table[
        (value >> 12) & 0x3F
    ];

    if (input_length >= 2) {
        output[2] = base64_table[
            (value >> 6) & 0x3F
        ];
    } else {
        output[2] = '=';
    }

    if (input_length == 3) {
        output[3] = base64_table[
            value & 0x3F
        ];
    } else {
        output[3] = '=';
    }
}

/* ---------------------------------------------------
 * Calculate the expected Base64 length.
 * --------------------------------------------------- */
size_t image_base64_encoded_size(void)
{
    return image_base64_encoded_size_for(stored_jpeg_size);
}

size_t image_base64_encoded_size_for(size_t input_size)
{
    return ((input_size + 2U) / 3U) * 4U;
}

/* ---------------------------------------------------
 * Verify the encoding algorithm.
 *
 * Standard test strings:
 * Man -> TWFu
 * Ma  -> TWE=
 * M   -> TQ==
 * --------------------------------------------------- */
bool image_base64_selftest(void)
{
    const uint8_t test1[] = {'M', 'a', 'n'};
    const uint8_t test2[] = {'M', 'a'};
    const uint8_t test3[] = {'M'};

    char output[4];

    encode_group(test1, 3, output);

    if (memcmp(output, "TWFu", 4) != 0) {
        return false;
    }

    encode_group(test2, 2, output);

    if (memcmp(output, "TWE=", 4) != 0) {
        return false;
    }

    encode_group(test3, 1, output);

    if (memcmp(output, "TQ==", 4) != 0) {
        return false;
    }

    return true;
}

/* ---------------------------------------------------
 * Encode the complete JPEG in small blocks.
 *
 * No large Base64 array is allocated.
 *
 * The callback will eventually send these blocks
 * through our HTTPS socket.
 * --------------------------------------------------- */
int image_base64_stream_bytes(
    const uint8_t *jpeg_data,
    size_t jpeg_length,
    base64_output_callback_t callback,
    void *context)
{
    char buffer[BASE64_BUFFER_SIZE];

    char group[4];

    size_t input_position = 0;
    size_t buffer_length = 0;
    size_t group_length;
    size_t remaining;

    int result;

    if (callback == NULL || jpeg_data == NULL || jpeg_length == 0U) {
        return -EINVAL;
    }

    while (input_position < jpeg_length) {

        remaining = jpeg_length - input_position;

        if (remaining >= 3) {
            group_length = 3;
        } else {
            group_length = remaining;
        }

        encode_group(
            &jpeg_data[input_position],
            group_length,
            group
        );

        memcpy(
            &buffer[buffer_length],
            group,
            4
        );

        buffer_length += 4;
        input_position += group_length;

        /* Send one full encoded block. */
        if (buffer_length == BASE64_BUFFER_SIZE) {

            result = callback(
                buffer,
                buffer_length,
                context
            );

            if (result != 0) {
                return result;
            }

            buffer_length = 0;
        }
    }

    /* Deliver any remaining encoded bytes. */
    if (buffer_length > 0) {

        result = callback(
            buffer,
            buffer_length,
            context
        );

        if (result != 0) {
            return result;
        }
    }

    return 0;
}

/* Preserve the proven stored-JPEG Base64 pathway. */
int image_base64_stream(base64_output_callback_t callback, void *context)
{
    return image_base64_stream_bytes(stored_jpeg, stored_jpeg_size,
                                     callback, context);
}
