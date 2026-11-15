
#include <zephyr/kernel.h>

#include <stdbool.h>

#include "camera_thread.h"
#include "image_data.h"
#include "pipeline_events.h"

#define CAMERA_THREAD_STACK_SIZE 2048
#define CAMERA_THREAD_PRIORITY 5

/* One capture request can be pending at a time. */
K_SEM_DEFINE(camera_request_sem, 0, 1);

/*
 * Camera worker thread.
 *
 * This is a simulated capture. We will replace
 * it with OV5640 hardware code in Project 19.
 */
static void camera_thread_entry(
    void *arg1,
    void *arg2,
    void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    while (1) {

        /*
         * Wait until the supervisor requests
         * a camera capture.
         *
         * K_FOREVER blocks this thread without
         * repeatedly polling the semaphore.
         */
        k_sem_take(
            &camera_request_sem,
            K_FOREVER
        );

        /*
         * Simulate camera initialization
         * and JPEG capture time.
         *
         * This delay is illustrative, not
         * an OV5640 measurement.
         */
        k_msleep(8000);

        /*
         * The JPEG is already stored in Flash.
         * Check that it contains valid markers.
         */
        if (image_data_is_jpeg() &&
            stored_jpeg_size > 0U) {

            k_event_post(
                &pipeline_events,
                EVENT_IMAGE_READY
            );

        } else {

            k_event_post(
                &pipeline_events,
                EVENT_IMAGE_FAILED
            );
        }
    }
}

/*
 * Statically create the camera thread.
 *
 * The thread starts at boot but immediately
 * blocks until a capture is requested.
 */
K_THREAD_DEFINE(
    camera_thread_id,
    CAMERA_THREAD_STACK_SIZE,
    camera_thread_entry,
    NULL,
    NULL,
    NULL,
    CAMERA_THREAD_PRIORITY,
    0,
    0
);

/*
 * Request a simulated capture.
 */
void camera_thread_start_capture(void)
{
    /* Clear any previous result. */
    k_event_clear(
        &pipeline_events,
        EVENT_IMAGE_READY | EVENT_IMAGE_FAILED
    );

    /* Wake the camera worker. */
    k_sem_give(&camera_request_sem);
}
