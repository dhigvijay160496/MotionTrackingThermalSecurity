#ifndef GMAIL_CLIENT_H
#define GMAIL_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A Google redirect acknowledges an HTTP response, not email delivery. */
#define GMAIL_RESULT_REDIRECT 1

typedef void (*gmail_output_t)(const char *message);

bool gmail_client_is_configured(void);
int gmail_send_test(gmail_output_t output);
int gmail_send_image(gmail_output_t output);

/* Send an encoded JPEG captured from the real OV5640 instead of Flash. */
int gmail_send_camera_image(gmail_output_t output,
                            const uint8_t *jpeg, size_t jpeg_length);

#endif
