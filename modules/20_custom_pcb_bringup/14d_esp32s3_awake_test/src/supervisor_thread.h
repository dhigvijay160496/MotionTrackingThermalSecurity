#ifndef SUPERVISOR_THREAD_H
#define SUPERVISOR_THREAD_H

#include <stdbool.h>

typedef void (*supervisor_output_t)(const char *message);

/* Start the supervisor worker. */
void supervisor_thread_start(supervisor_output_t output);

/* Queue one manually requested image email. */
int supervisor_thread_request_image_email(void);

/* Check whether an image email is queued or sending. */
bool supervisor_thread_image_email_busy(void);

#endif