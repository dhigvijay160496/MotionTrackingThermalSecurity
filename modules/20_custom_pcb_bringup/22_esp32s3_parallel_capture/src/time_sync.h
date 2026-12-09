
#ifndef TIME_SYNC_H
#define TIME_SYNC_H

#include <stdbool.h>

typedef void (*time_output_callback_t)(const char *message);

int time_sync_now(time_output_callback_t output);

bool time_sync_is_ready(void);

#endif
