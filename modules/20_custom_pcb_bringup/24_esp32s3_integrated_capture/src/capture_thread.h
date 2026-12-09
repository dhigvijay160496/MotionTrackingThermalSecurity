#ifndef CAPTURE_THREAD_H
#define CAPTURE_THREAD_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

typedef void (*capture_output_t)(const char *message);

/* Give the thread its output callback. Call once from main(). */
void capture_thread_start(capture_output_t output);

/* Ask the capture thread to take one OV5640 frame and encode it to JPEG.
 * Returns 0 if started, -EBUSY if a capture is already running.
 * Completion is signalled on pipeline_events: EVENT_IMAGE_READY or
 * EVENT_IMAGE_FAILED. Both bits are cleared when a new request is accepted. */
int capture_thread_request(void);
bool capture_thread_is_busy(void);

/* Valid only after EVENT_IMAGE_READY. Buffer stays valid until next request. */
int capture_thread_get_jpeg(const uint8_t **jpeg, size_t *length);

#endif
