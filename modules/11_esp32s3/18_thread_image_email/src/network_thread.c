
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "network_thread.h"
#include "pipeline_events.h"
#include "wifi_manager.h"
#include "time_sync.h"

#define NETWORK_THREAD_STACK_SIZE 4096
#define NETWORK_THREAD_PRIORITY 6

#define WIFI_START_DELAY_MS 5000
#define WIFI_RETRY_DELAY_MS 5000
#define WIFI_CONNECT_TIMEOUT_MS 20000

/*
 * The thread is created at boot but does not
 * start network operations until main() signals it.
 */
K_SEM_DEFINE(network_start_sem, 0, 1);

/*
 * A manual connect command can wake the worker
 * before the initial delay or retry delay expires.
 */
K_SEM_DEFINE(connect_request_sem, 0, 1);

static network_output_t output_callback;

static atomic_t connection_requested = ATOMIC_INIT(0);
static atomic_t time_sync_requested = ATOMIC_INIT(0);

/* Print through the application's UART callback. */
static void network_print(const char *message)
{
    if (output_callback != NULL) {
        output_callback(message);
    }
}

/*
 * Wait for an IP address after requesting Wi-Fi.
 *
 * This loop sleeps between checks, allowing the
 * camera thread and main thread to run.
 */
static bool wait_for_ipv4(int64_t request_time_ms)
{
    while (!wifi_manager_has_ip()) {

        if (wifi_manager_connection_failed()) {
            return false;
        }

        if (k_uptime_get() - request_time_ms >=
            WIFI_CONNECT_TIMEOUT_MS) {
            return false;
        }

        k_msleep(100);
    }

    return true;
}

/*
 * Perform one connection attempt.
 */
static bool connect_wifi(void)
{
    char message[128];
    int result;
    int64_t request_time_ms;
    int64_t ready_time_ms;

    network_print("\n[Network] Requesting Wi-Fi...\n");

    request_time_ms = k_uptime_get();

    atomic_set(&connection_requested, 1);

    result = wifi_manager_start();

    snprintf(
        message,
        sizeof(message),
        "[Network] Wi-Fi request result: %d\n",
        result
    );

    network_print(message);

    if (result != 0) {
        network_print("[Network] Request rejected.\n");
        return false;
    }

    if (!wait_for_ipv4(request_time_ms)) {

        network_print(
            "[Network] Wi-Fi failed or DHCP timed out.\n"
        );

        /*
         * If the driver has not reported a failure,
         * explicitly disconnect the timed-out attempt.
         */
        if (!wifi_manager_connection_failed()) {
            wifi_manager_disconnect();
        }

        return false;
    }

    ready_time_ms = k_uptime_get();

    snprintf(
        message,
        sizeof(message),
        "[Network] IPv4 ready at %lld ms\n",
        (long long)ready_time_ms
    );

    network_print(message);

    snprintf(
        message,
        sizeof(message),
        "[Network] Wi-Fi + DHCP took %lld ms\n",
        (long long)(ready_time_ms - request_time_ms)
    );

    network_print(message);

    return true;
}

/*
 * Network worker.
 *
 * It owns Wi-Fi connection attempts, recovery,
 * and automatic time synchronization.
 */
static void network_thread_entry(
    void *arg1,
    void *arg2,
    void *arg3)
{
    int result;

    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    k_sem_take(&network_start_sem, K_FOREVER);

    network_print("\n[Network] Worker started.\n");

    /*
     * Wait up to five seconds before first Wi-Fi
     * attempt, unless connect is requested earlier.
     */
    (void)k_sem_take(
        &connect_request_sem,
        K_MSEC(WIFI_START_DELAY_MS)
    );

    while (1) {

        /*
         * Step 1: Establish network connection.
         */
        if (!wifi_manager_has_ip()) {

            k_event_clear(
                &pipeline_events,
                EVENT_NETWORK_READY
            );

            if (!connect_wifi()) {

                network_print(
                    "[Network] Retry in 5 seconds.\n"
                );

                (void)k_sem_take(
                    &connect_request_sem,
                    K_MSEC(WIFI_RETRY_DELAY_MS)
                );

                continue;
            }
        }

        /*
         * Step 2: Synchronize time.
         *
         * The clock must be valid before HTTPS
         * certificate-date verification.
         */
        if (!time_sync_is_ready() ||
            atomic_get(&time_sync_requested) != 0) {

            atomic_set(&time_sync_requested, 0);

            network_print(
                "\n[Network] Synchronizing UTC clock...\n"
            );

            result = time_sync_now(network_print);

            if (result != 0) {

                network_print(
                    "[Network] SNTP failed. Retrying later.\n"
                );

                k_msleep(WIFI_RETRY_DELAY_MS);
                continue;
            }

            network_print(
                "[Network] UTC clock synchronized.\n"
            );
        }

        /*
         * Step 3: Notify the supervisor.
         *
         * Both IPv4 and the synchronized clock
         * are required before NETWORK_READY.
         */
        if (wifi_manager_has_ip() &&
            time_sync_is_ready()) {

            if (!(k_event_test(
                    &pipeline_events,
                    EVENT_NETWORK_READY) &
                    EVENT_NETWORK_READY)) {

                k_event_post(
                    &pipeline_events,
                    EVENT_NETWORK_READY
                );

                network_print(
                    "[Network] NETWORK_READY\n"
                );
            }

        } else {

            k_event_clear(
                &pipeline_events,
                EVENT_NETWORK_READY
            );
        }

        k_msleep(250);
    }
}

/*
 * Create the worker automatically at boot.
 */
K_THREAD_DEFINE(
    network_thread_id,
    NETWORK_THREAD_STACK_SIZE,
    network_thread_entry,
    NULL,
    NULL,
    NULL,
    NETWORK_THREAD_PRIORITY,
    0,
    0
);

/* Start the worker after UART initialization. */
void network_thread_start(network_output_t output)
{
    output_callback = output;

    k_sem_give(&network_start_sem);
}

/* Request an earlier connection or retry. */
void network_thread_request_connect(void)
{
    if (!wifi_manager_has_ip()) {
        k_sem_give(&connect_request_sem);
    }
}

/* Request SNTP synchronization from the worker. */
void network_thread_request_time_sync(void)
{
    atomic_set(&time_sync_requested, 1);
}

bool network_thread_has_requested(void)
{
    return atomic_get(&connection_requested) != 0;
}
