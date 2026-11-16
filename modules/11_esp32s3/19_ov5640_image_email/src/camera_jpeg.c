/*
 * Compact baseline JPEG encoder written for this project's 160x120 RGB565
 * camera. Uses 4:4:4 sampling, integer separable DCT, two fixed quantization
 * tables, and legal custom JPEG Huffman tables. No external libraries needed.
 * Supports one image at a time; output is static to limit runtime allocations.
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "camera_jpeg.h"

#define FRAME_WIDTH 160
#define FRAME_HEIGHT 120
/* JPEG output is stored in the unused first DMA frame buffer.
 * No extra 64-KB static output allocation is required.
 */

struct jpeg_writer {
    uint8_t *output;
    size_t capacity;
    size_t length;
    unsigned int bits;
    unsigned int bit_count;
    int error;
};

static const int16_t basis[8][8] = {
    { 181,  181,  181,  181,  181,  181,  181,  181},
    { 251,  213,  142,   50,  -50, -142, -213, -251},
    { 237,   98,  -98, -237, -237,  -98,   98,  237},
    { 213,  -50, -251, -142,  142,  251,   50, -213},
    { 181, -181, -181,  181,  181, -181, -181,  181},
    { 142, -251,   50,  213, -213,  -50,  251, -142},
    {  98, -237,  237,  -98,  -98,  237, -237,   98},
    {  50, -142,  213, -251,  251, -213,  142,  -50}
};

static const uint8_t zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/* Quality 75 luminance/chrominance quantization tables, natural order. */
static const uint8_t qtable[2][64] = {
    {
         8,  6,  5,  8, 12, 20, 26, 31,
         6,  6,  7, 10, 13, 29, 30, 28,
         7,  7,  8, 12, 20, 29, 35, 28,
         7,  9, 11, 15, 26, 44, 40, 31,
         9, 11, 19, 28, 34, 55, 52, 39,
        12, 18, 28, 32, 41, 52, 57, 46,
        25, 32, 39, 44, 52, 61, 60, 51,
        36, 46, 48, 49, 56, 50, 52, 50
    },
    {
         9,  9, 12, 24, 50, 50, 50, 50,
         9, 11, 13, 33, 50, 50, 50, 50,
        12, 13, 28, 50, 50, 50, 50, 50,
        24, 33, 50, 50, 50, 50, 50, 50,
        50, 50, 50, 50, 50, 50, 50, 50,
        50, 50, 50, 50, 50, 50, 50, 50,
        50, 50, 50, 50, 50, 50, 50, 50,
        50, 50, 50, 50, 50, 50, 50, 50
    }
};

/* JPEG canonical DC codes: each category 0..11 uses 4 bits.
 * AC codes: EOB=2 bits, ZRL=5 bits, other (run,size) pairs=9 bits.
 * This is less compact than an optimized AC table but entirely valid JPEG.
 */
static uint16_t dc_codes[12];
static uint8_t dc_lengths[12];
static uint16_t ac_codes[256];
static uint8_t ac_lengths[256];

static void put_byte(struct jpeg_writer *w, uint8_t value)
{
    if (w->length >= w->capacity) {
        w->error = -ENOSPC;
        return;
    }
    w->output[w->length++] = value;
}

static void put_word(struct jpeg_writer *w, uint16_t value)
{
    put_byte(w, (uint8_t)(value >> 8));
    put_byte(w, (uint8_t)value);
}

static void marker(struct jpeg_writer *w, uint8_t value)
{
    put_byte(w, 0xFF);
    put_byte(w, value);
}

static void put_bits(struct jpeg_writer *w, unsigned int value, unsigned int count)
{
    if (count == 0U) {
        return;
    }
    /* bit_count is always below eight on entry. */
    w->bits = (w->bits << count) | (value & ((1U << count) - 1U));
    w->bit_count += count;
    while (w->bit_count >= 8U) {
        w->bit_count -= 8U;
        uint8_t b = (uint8_t)(w->bits >> w->bit_count);
        put_byte(w, b);
        if (b == 0xFFU) {
            put_byte(w, 0x00); /* JPEG entropy byte stuffing. */
        }
    }
    w->bits &= (1U << w->bit_count) - 1U;
}

static void init_codes(void)
{
    /* In canonical order: len=2 one EOB, len=5 one ZRL,
     * len=9 all 160 other AC symbols (runs 0..15, sizes 1..10).
     */
    uint32_t code = 0;
    dc_lengths[0] = 4;
    for (int category = 0; category < 12; category++) {
        dc_codes[category] = (uint16_t)category;
        dc_lengths[category] = 4;
    }
    ac_codes[0x00] = 0;
    ac_lengths[0x00] = 2;
    /* After single code of length two, advance to length five. */
    code = (1U << 3);
    ac_codes[0xF0] = (uint16_t)code;
    ac_lengths[0xF0] = 5;
    /* Advance to length nine: (8+1)*16 = 144. */
    code = 9U << 4;
    for (int run = 0; run < 16; run++) {
        for (int size = 1; size <= 10; size++) {
            unsigned int symbol = (unsigned int)(run * 16 + size);
            ac_codes[symbol] = (uint16_t)code++;
            ac_lengths[symbol] = 9;
        }
    }
}

static void write_headers(struct jpeg_writer *w)
{
    marker(w, 0xD8); /* SOI */

    marker(w, 0xE0); /* JFIF APP0 */
    put_word(w, 16);
    put_byte(w, 'J'); put_byte(w, 'F'); put_byte(w, 'I'); put_byte(w, 'F');
    put_byte(w, 0); put_byte(w, 1); put_byte(w, 1); put_byte(w, 0);
    put_word(w, 1); put_word(w, 1); put_byte(w, 0); put_byte(w, 0);

    marker(w, 0xDB); /* 2 quantization tables */
    put_word(w, 132);
    for (int t = 0; t < 2; t++) {
        put_byte(w, (uint8_t)t);
        for (int k = 0; k < 64; k++) {
            put_byte(w, qtable[t][zigzag[k]]);
        }
    }

    marker(w, 0xC0); /* Baseline SOF0 */
    put_word(w, 17);
    put_byte(w, 8);
    put_word(w, FRAME_HEIGHT);
    put_word(w, FRAME_WIDTH);
    put_byte(w, 3);
    for (int c = 0; c < 3; c++) {
        put_byte(w, (uint8_t)(c + 1));
        put_byte(w, 0x11);  /* 1x1 sampling */
        put_byte(w, (uint8_t)(c == 0 ? 0 : 1));
    }

    marker(w, 0xC4); /* Huffman tables: class/id 0 DC, class/id 0 AC */
    put_word(w, 210);
    put_byte(w, 0x00); /* DC0 */
    for (int n = 1; n <= 16; n++) {
        put_byte(w, (uint8_t)(n == 4 ? 12 : 0));
    }
    for (int symbol = 0; symbol < 12; symbol++) {
        put_byte(w, (uint8_t)symbol);
    }
    put_byte(w, 0x10); /* AC0 */
    for (int n = 1; n <= 16; n++) {
        put_byte(w, (uint8_t)(n == 2 ? 1 : n == 5 ? 1 : n == 9 ? 160 : 0));
    }
    put_byte(w, 0x00); /* EOB */
    put_byte(w, 0xF0); /* ZRL */
    for (int run = 0; run < 16; run++) {
        for (int size = 1; size <= 10; size++) {
            put_byte(w, (uint8_t)(run * 16 + size));
        }
    }

    marker(w, 0xDA); /* SOS */
    put_word(w, 12);
    put_byte(w, 3);
    for (int c = 0; c < 3; c++) {
        put_byte(w, (uint8_t)(c + 1));
        put_byte(w, 0x00); /* DC0 / AC0 */
    }
    put_byte(w, 0);
    put_byte(w, 63);
    put_byte(w, 0);
}

static unsigned int category_of(int value)
{
    unsigned int magnitude = (unsigned int)(value < 0 ? -value : value);
    unsigned int size = 0;
    while (magnitude != 0U) {
        size++;
        magnitude >>= 1;
    }
    return size;
}

static unsigned int amplitude_bits(int value, unsigned int count)
{
    if (value < 0) {
        return (unsigned int)(value - 1 + (1 << count));
    }
    return (unsigned int)value;
}

static int32_t round_divide(int64_t numerator, int64_t divisor)
{
    if (numerator >= 0) {
        return (int32_t)((numerator + divisor / 2) / divisor);
    }
    return -(int32_t)((-numerator + divisor / 2) / divisor);
}

static void dct_and_quantize(const int16_t pixels[8][8],
                             const uint8_t *quant, int16_t coeff[64])
{
    int32_t temp[8][8];
    for (int y = 0; y < 8; y++) {
        for (int u = 0; u < 8; u++) {
            int32_t sum = 0;
            for (int x = 0; x < 8; x++) {
                sum += (int32_t)basis[u][x] * pixels[y][x];
            }
            temp[y][u] = sum;
        }
    }
    for (int v = 0; v < 8; v++) {
        for (int u = 0; u < 8; u++) {
            int64_t sum = 0;
            for (int y = 0; y < 8; y++) {
                sum += (int64_t)basis[v][y] * temp[y][u];
            }
            int32_t value = round_divide(sum, 262144LL * quant[v * 8 + u]);
            /* Baseline AC amplitude categories are at most ten bits. */
            if ((v != 0 || u != 0) && value > 1023) value = 1023;
            if ((v != 0 || u != 0) && value < -1023) value = -1023;
            coeff[v * 8 + u] = (int16_t)value;
        }
    }
}

static void huffman_block(struct jpeg_writer *w, const int16_t coeff[64],
                          int *previous_dc)
{
    int dc = (int)coeff[0];
    int difference = dc - *previous_dc;
    *previous_dc = dc;
    unsigned int size = category_of(difference);
    if (size >= 12U) { w->error = -ERANGE; return; }
    put_bits(w, dc_codes[size], dc_lengths[size]);
    put_bits(w, amplitude_bits(difference, size), size);

    int last_nonzero = 0;
    for (int k = 1; k < 64; k++) {
        if (coeff[zigzag[k]] != 0) last_nonzero = k;
    }
    int run = 0;
    for (int k = 1; k <= last_nonzero; k++) {
        int value = coeff[zigzag[k]];
        if (value == 0) { run++; continue; }
        while (run >= 16) {
            put_bits(w, ac_codes[0xF0], ac_lengths[0xF0]);
            run -= 16;
        }
        size = category_of(value);
        if (size == 0U || size > 10U) { w->error = -ERANGE; return; }
        unsigned int symbol = (unsigned int)(run * 16) + size;
        put_bits(w, ac_codes[symbol], ac_lengths[symbol]);
        put_bits(w, amplitude_bits(value, size), size);
        run = 0;
    }
    if (last_nonzero < 63) {
        put_bits(w, ac_codes[0x00], ac_lengths[0x00]);
    }
}

int camera_jpeg_encode_rgb565(const uint8_t *rgb565, size_t rgb565_length,
                              uint8_t *jpeg_output, size_t jpeg_capacity,
                              size_t *jpeg_length)
{
    if (rgb565 == NULL || jpeg_output == NULL || jpeg_length == NULL ||
        jpeg_capacity == 0U ||
        rgb565_length != (size_t)FRAME_WIDTH * FRAME_HEIGHT * 2U) {
        return -EINVAL;
    }
    /* Avoid overwriting the input image while encoding. */
    if ((uintptr_t)jpeg_output < (uintptr_t)rgb565 + rgb565_length &&
        (uintptr_t)rgb565 < (uintptr_t)jpeg_output + jpeg_capacity) {
        return -EINVAL;
    }
    struct jpeg_writer w = { .output = jpeg_output, .capacity = jpeg_capacity };
    int previous_dc[3] = {0};
    init_codes();
    write_headers(&w);

    for (int by = 0; by < FRAME_HEIGHT; by += 8) {
        for (int bx = 0; bx < FRAME_WIDTH; bx += 8) {
            int16_t planes[3][8][8];
            for (int y = 0; y < 8; y++) {
                for (int x = 0; x < 8; x++) {
                    size_t offset = 2U * ((size_t)(by + y) * FRAME_WIDTH + (bx + x));
                    uint16_t pixel = (uint16_t)rgb565[offset] |
                                     ((uint16_t)rgb565[offset + 1] << 8);
                    int r = ((pixel >> 11) & 31) * 255 / 31;
                    int g = ((pixel >> 5) & 63) * 255 / 63;
                    int b = (pixel & 31) * 255 / 31;
                    int yy = (77 * r + 150 * g + 29 * b + 128) >> 8;
                    int cb = 128 + ((-43 * r - 85 * g + 128 * b + 128) >> 8);
                    int cr = 128 + ((128 * r - 107 * g - 21 * b + 128) >> 8);
                    planes[0][y][x] = (int16_t)(yy - 128);
                    planes[1][y][x] = (int16_t)(cb - 128);
                    planes[2][y][x] = (int16_t)(cr - 128);
                }
            }
            for (int component = 0; component < 3; component++) {
                int16_t coeff[64];
                dct_and_quantize(planes[component], qtable[component == 0 ? 0 : 1], coeff);
                huffman_block(&w, coeff, &previous_dc[component]);
            }
            if (w.error != 0) return w.error;
        }
    }

    /* Pad entropy-coded stream with 1 bits, then EOI. */
    if (w.bit_count != 0U) {
        unsigned int count = 8U - w.bit_count;
        put_bits(&w, (1U << count) - 1U, count);
    }
    marker(&w, 0xD9);
    if (w.error != 0) return w.error;
    *jpeg_length = w.length;
    return 0;
}
