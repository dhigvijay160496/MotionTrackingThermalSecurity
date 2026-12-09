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
#define NETWORK_THREAD_PRIORITY   6

#define WIFI_AUTO_START           0
#define WIFI_START_DELAY_MS       5000
#define WIFI_RETRY_DELAY_MS       5000
#define WIFI_CONNECT_TIMEOUT_MS   20000

K_SEM_DEFINE(network_start_sem, 0, 1);
K_SEM_DEFINE(connect_request_sem, 0, 1);

static network_output_t output_callback;
static atomic_t connection_requested = ATOMIC_INIT(0);
static atomic_t time_sync_requested = ATOMIC_INIT(0);

static void network_print(const char *message)
{
    if (output_callback != NULL) {
        output_callback(message);
    }
}

static bool wait_for_ipv4(int64_t request_time_ms)
{
    while (!wifi_manager_has_ip()) {
        if (wifi_manager_connection_failed()) {
            return false;
        }
        if (k_uptime_get() - request_time_ms >= WIFI_CONNECT_TIMEOUT_MS) {
            return false;
        }
        k_msleep(100);
    }
    return true;
}

static bool connect_wifi(void)
{
    int64_t request_time_ms = k_uptime_get();
    int result;
    char message[112];

    atomic_set(&connection_requested, 1);
    result = wifi_manager_start();
    snprintf(message, sizeof(message), "[Network] wifi_manager_start rc=%d\n", result);
    network_print(message);

    if (result != 0) {
        network_print("[Network] Wi-Fi connect request rejected.\n");
        return false;
    }

    if (!wait_for_ipv4(request_time_ms)) {
        struct wifi_event_debug info;
        wifi_manager_get_last_event_debug(&info);
        snprintf(message, sizeof(message),
                 "[Network] failed: event=%d status=%d code=%d reason=%d\n",
                 info.event_type, info.status, info.status_code, info.reason_code);
        network_print(message);
        network_print("[Network] Wi-Fi failed or DHCP timed out. Retrying...\n");
        if (!wifi_manager_connection_failed()) {
            wifi_manager_disconnect();
        }
        return false;
    }

    return true;
}

static void network_thread_entry(void *arg1, void *arg2, void *arg3)
{
    char ip[16];
    char message[96];

    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    k_sem_take(&network_start_sem, K_FOREVER);
#if WIFI_AUTO_START
    (void)k_sem_take(&connect_request_sem, K_MSEC(WIFI_START_DELAY_MS));
#else
    /* First PCB test: wait for the manual connect command. */
    network_print("[Network] Waiting for connect command.\n");
    k_sem_take(&connect_request_sem, K_FOREVER);
#endif

    while (1) {
        if (!wifi_manager_has_ip()) {
            k_event_clear(&pipeline_events, EVENT_NETWORK_READY);

            if (!connect_wifi()) {
                (void)k_sem_take(&connect_request_sem, K_MSEC(WIFI_RETRY_DELAY_MS));
                continue;
            }
        }

        if (!time_sync_is_ready() || atomic_get(&time_sync_requested) != 0) {
            atomic_set(&time_sync_requested, 0);

            if (time_sync_now(network_print) != 0) {
                network_print("[Network] SNTP failed. Retrying...\n");
                k_msleep(WIFI_RETRY_DELAY_MS);
                continue;
            }
        }

        if (wifi_manager_has_ip() && time_sync_is_ready()) {
            if ((k_event_test(&pipeline_events, EVENT_NETWORK_READY) &
                 EVENT_NETWORK_READY) == 0U) {
                k_event_post(&pipeline_events, EVENT_NETWORK_READY);

                if (wifi_manager_get_ip(ip, sizeof(ip)) == 0) {
                    snprintf(message, sizeof(message),
                             "\n[Network] Ready (IP: %s)\n", ip);
                    network_print(message);
                } else {
                    network_print("\n[Network] Ready\n");
                }
            }
        } else {
            k_event_clear(&pipeline_events, EVENT_NETWORK_READY);
        }

        k_msleep(250);
    }
}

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

void network_thread_start(network_output_t output)
{
    output_callback = output;
    k_sem_give(&network_start_sem);
}

void network_thread_request_connect(void)
{
    if (!wifi_manager_has_ip()) {
        k_sem_give(&connect_request_sem);
    }
}

void network_thread_request_time_sync(void)
{
    atomic_set(&time_sync_requested, 1);
}

bool network_thread_has_requested(void)
{
    return atomic_get(&connection_requested) != 0;
}