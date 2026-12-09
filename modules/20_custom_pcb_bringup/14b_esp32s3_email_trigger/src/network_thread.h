#ifndef NETWORK_THREAD_H
#define NETWORK_THREAD_H

#include <stdbool.h>

typedef void (*network_output_t)(const char *message);

void network_thread_start(network_output_t output);
void network_thread_request_connect(void);
void network_thread_request_time_sync(void);
bool network_thread_has_requested(void);

#endif