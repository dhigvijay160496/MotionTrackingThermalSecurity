
#ifndef HTTPS_CLIENT_H
#define HTTPS_CLIENT_H

typedef void (*https_output_callback_t)(const char *message);

int https_client_test(https_output_callback_t output);

#endif
