
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "supervisor_thread.h"
#include "pipeline_events.h"
#include "image_data.h"
#include "wifi_manager.h"
#include "time_sync.h"
#include "gmail_client.h"

#define SUPERVISOR_STACK_SIZE 8192
#define SUPERVISOR_PRIORITY 7

#define REQUIRED_EVENTS \
    (EVENT_IMAGE_READY | EVENT_NETWORK_READY)

/*
 * Start signal from main().
 */
K_SEM_DEFINE(supervisor_start_sem, 0, 1);

/*
 * Manual email request.
 *
 * Maximum pending count is one.
 */
K_SEM_DEFINE(image_email_sem, 0, 1);

static supervisor_output_t output_callback;

/*
 * Shared flags are atomic because main()
 * and the supervisor access them.
 */
static atomic_t pipeline_ready = ATOMIC_INIT(0);
static atomic_t image_email_busy = ATOMIC_INIT(0);

static void supervisor_print(const char *message)
{
    if (output_callback != NULL) {
        output_callback(message);
    }
}

/*
 * Wait until both image and network
 * preparation have completed.
 */
static bool wait_for_pipeline(void)
{
    bool camera_reported = false;
    bool timeout_reported = false;

    uint32_t received_events;
    uint32_t camera_events;

    int64_t start_time_ms = k_uptime_get();

    char message[128];

    while (1) {

        received_events = k_event_wait_all(
            &pipeline_events,
            REQUIRED_EVENTS,
            false,
            K_MSEC(250)
        );

        camera_events = k_event_test(
            &pipeline_events,
            EVENT_IMAGE_READY | EVENT_IMAGE_FAILED
        );

        if (camera_events & EVENT_IMAGE_FAILED) {

            supervisor_print(
                "\n[Supervisor] IMAGE_FAILED\n"
            );

            return false;
        }

        if (!camera_reported &&
            (camera_events & EVENT_IMAGE_READY)) {

            snprintf(
                message,
                sizeof(message),
                "\n[Supervisor] IMAGE_READY: %u bytes\n",
                (unsigned int)stored_jpeg_size
            );

            supervisor_print(message);

            camera_reported = true;
        }

        if ((received_events & REQUIRED_EVENTS) ==
                REQUIRED_EVENTS &&
            wifi_manager_has_ip() &&
            time_sync_is_ready()) {

            snprintf(
                message,
                sizeof(message),
                "\n[Supervisor] IMAGE_READY + NETWORK_READY\n"
                "[Supervisor] Both tasks completed at %lld ms\n",
                (long long)k_uptime_get()
            );

            supervisor_print(message);

            atomic_set(&pipeline_ready, 1);

            supervisor_print(
                "[Supervisor] Pipeline preparation PASSED.\n"
            );

            return true;
        }

        if (!timeout_reported &&
            k_uptime_get() - start_time_ms >= 60000) {

            supervisor_print(
                "\n[Supervisor] Still waiting for readiness.\n"
            );

            timeout_reported = true;
        }

        if (received_events != 0U) {
            k_msleep(100);
        }
    }
}

/*
 * Perform one manually requested email
 * transmission using the stored JPEG.
 */
static void send_image_email(void)
{
    int result;
    char message[100];

    /*
     * Network state may have changed since
     * the original readiness event.
     */
    if (!wifi_manager_has_ip() ||
        !time_sync_is_ready()) {

        supervisor_print(
            "\n[Supervisor] Email cancelled: "
            "network or clock not ready.\n"
        );

        return;
    }

    if (!image_data_is_jpeg()) {

        supervisor_print(
            "\n[Supervisor] Email cancelled: "
            "JPEG markers invalid.\n"
        );

        return;
    }

    supervisor_print(
        "\n[Supervisor] Starting JPEG email transmission.\n"
    );

    result = gmail_send_image(supervisor_print);

    /*
     * A Google redirect may follow a
     * successful POST. Our current client
     * does not follow it to confirm delivery.
     */
    if (result == GMAIL_RESULT_REDIRECT) {

        supervisor_print(
            "[Supervisor] Google returned a redirect.\n"
            "[Supervisor] Check inbox before retrying.\n"
        );

    } else if (result == 0) {

        supervisor_print(
            "[Supervisor] Gmail request completed.\n"
            "[Supervisor] Confirm delivery in inbox.\n"
        );

    } else {

        snprintf(
            message,
            sizeof(message),
            "[Supervisor] Gmail request failed: %d\n",
            result
        );

        supervisor_print(message);
    }

    supervisor_print(
        "[Supervisor] Email operation finished.\n"
    );
}

/*
 * Supervisor thread entry.
 */
static void supervisor_thread_entry(
    void *arg1,
    void *arg2,
    void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    /*
     * Wait until UART is initialized
     * and main() starts the supervisor.
     */
    k_sem_take(
        &supervisor_start_sem,
        K_FOREVER
    );

    supervisor_print(
        "\n[Supervisor] Worker started.\n"
    );

    /*
     * Phase 1: Wait for image and network.
     */
    if (!wait_for_pipeline()) {

        supervisor_print(
            "[Supervisor] Pipeline stopped.\n"
        );

        return;
    }

    /*
     * Phase 2: Wait for manual email commands.
     *
     * No email is sent automatically.
     */
    supervisor_print(
        "[Supervisor] Waiting for manual image email request.\n"
    );

    while (1) {

        k_sem_take(
            &image_email_sem,
            K_FOREVER
        );

        send_image_email();

        /*
         * Allow another request only after
         * the current operation finishes.
         */
        atomic_set(
            &image_email_busy,
            0
        );
    }
}

/*
 * Create the supervisor thread at boot.
 *
 * This uses a larger stack because the
 * worker now performs HTTPS/TLS operations.
 */
K_THREAD_DEFINE(
    supervisor_thread_id,
    SUPERVISOR_STACK_SIZE,
    supervisor_thread_entry,
    NULL,
    NULL,
    NULL,
    SUPERVISOR_PRIORITY,
    0,
    0
);

void supervisor_thread_start(
    supervisor_output_t output)
{
    output_callback = output;

    k_sem_give(
        &supervisor_start_sem
    );
}

/*
 * Called from the UART main thread.
 *
 * Returns:
 *  0       Request queued
 * -EAGAIN  Pipeline/network not ready
 * -EBUSY   Previous email still pending
 */
int supervisor_thread_request_image_email(void)
{
    if (atomic_get(&pipeline_ready) == 0 ||
        !wifi_manager_has_ip() ||
        !time_sync_is_ready()) {

        return -EAGAIN;
    }

    /*
     * Atomically change busy from 0 to 1.
     * This prevents duplicate requests while
     * one is queued or being transmitted.
     */
    if (!atomic_cas(
            &image_email_busy,
            0,
            1)) {

        return -EBUSY;
    }

    k_sem_give(
        &image_email_sem
    );

    return 0;
}

bool supervisor_thread_image_email_busy(void)
{
    return atomic_get(&image_email_busy) != 0;
}
