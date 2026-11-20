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
#define SUPERVISOR_PRIORITY   7

K_SEM_DEFINE(supervisor_start_sem, 0, 1);
K_SEM_DEFINE(image_email_sem, 0, 1);

static supervisor_output_t output_callback;
static atomic_t pipeline_ready = ATOMIC_INIT(0);
static atomic_t image_email_busy = ATOMIC_INIT(0);

static void supervisor_print(const char *message)
{
    if (output_callback != NULL) {
        output_callback(message);
    }
}

static void wait_for_network(void)
{
    while (1) {
        uint32_t events = k_event_wait_all(
            &pipeline_events,
            EVENT_NETWORK_READY,
            false,
            K_MSEC(250)
        );

        if ((events & EVENT_NETWORK_READY) != 0U &&
            wifi_manager_has_ip() &&
            time_sync_is_ready()) {
            atomic_set(&pipeline_ready, 1);
            return;
        }
    }
}

static void send_image_email(void)
{
    int result;
    char message[96];

    if (!wifi_manager_has_ip() || !time_sync_is_ready()) {
        supervisor_print("[Supervisor] Cancelled: network or clock not ready.\n");
        return;
    }

    if (!image_data_is_jpeg()) {
        supervisor_print("[Supervisor] Cancelled: JPEG markers invalid.\n");
        return;
    }

    result = gmail_send_image(supervisor_print);

    if (result == GMAIL_RESULT_REDIRECT) {
        supervisor_print("[Supervisor] Stored JPEG sent (HTTP 302). Check inbox.\n");
    } else if (result == 0) {
        supervisor_print("[Supervisor] Stored JPEG sent. Check inbox.\n");
    } else {
        snprintf(message, sizeof(message),
                 "[Supervisor] Gmail request failed: %d\n", result);
        supervisor_print(message);
    }
}

static void supervisor_thread_entry(void *arg1, void *arg2, void *arg3)
{
    ARG_UNUSED(arg1);
    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);

    k_sem_take(&supervisor_start_sem, K_FOREVER);
    wait_for_network();

    while (1) {
        k_sem_take(&image_email_sem, K_FOREVER);
        send_image_email();
        atomic_set(&image_email_busy, 0);
    }
}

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

void supervisor_thread_start(supervisor_output_t output)
{
    output_callback = output;
    k_sem_give(&supervisor_start_sem);
}

int supervisor_thread_request_image_email(void)
{
    if (atomic_get(&pipeline_ready) == 0 ||
        !wifi_manager_has_ip() ||
        !time_sync_is_ready()) {
        return -EAGAIN;
    }

    if (!atomic_cas(&image_email_busy, 0, 1)) {
        return -EBUSY;
    }

    k_sem_give(&image_email_sem);
    return 0;
}

bool supervisor_thread_image_email_busy(void)
{
    return atomic_get(&image_email_busy) != 0;
}