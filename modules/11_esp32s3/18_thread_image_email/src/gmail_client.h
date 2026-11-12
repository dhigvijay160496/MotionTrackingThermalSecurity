#ifndef GMAIL_CLIENT_H
#define GMAIL_CLIENT_H

#include <stdbool.h>

/* A Google redirect acknowledges an HTTP response, not email delivery. */
#define GMAIL_RESULT_REDIRECT 1

typedef void (*gmail_output_t)(const char *message);

bool gmail_client_is_configured(void);
int gmail_send_test(gmail_output_t output);
int gmail_send_image(gmail_output_t output);

#endif
