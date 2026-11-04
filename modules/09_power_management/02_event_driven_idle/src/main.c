
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Timing configuration */
#define WAKE_INTERVAL_MS 2000
#define PROCESSING_TIME_US 5000

/*
 * Semaphore:
 * Starts empty.
 * Maximum pending signals = 1.
 */
K_SEM_DEFINE(wake_sem, 0, 1);

/*
 * Timer expiration callback.
 *
 * This executes in interrupt context.
 * It must not sleep or perform lengthy processing.
 */
void wake_timer_handler(struct k_timer *timer_id)
{
    (void)timer_id;

    /* Notify main thread that an event occurred */
    k_sem_give(&wake_sem);
}

/* Create the periodic kernel timer */
K_TIMER_DEFINE(wake_timer, wake_timer_handler, NULL);

int main(void)
{
    uint32_t wake_count = 0;

    int64_t previous_wake_time;
    int64_t current_wake_time;

    int64_t processing_start;
    int64_t processing_end;

    int ret;

    printk("\n================================\n");
    printk("Zephyr Event-Driven Idle Demo\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("Wake interval: 2000 ms\n");
    printk("Simulated processing: 5000 us\n\n");

    /* Record the starting time */
    previous_wake_time = k_uptime_get();

    /* Start a periodic two-second timer */
    k_timer_start(
        &wake_timer,
        K_MSEC(WAKE_INTERVAL_MS),
        K_MSEC(WAKE_INTERVAL_MS)
    );

    printk("[MAIN] Timer started\n");
    printk("[MAIN] Waiting for first event...\n");

    while (1) {

        /*
         * Main thread blocks here.
         *
         * It does not continuously check the timer.
         */
        ret = k_sem_take(&wake_sem, K_FOREVER);

        if (ret != 0) {
            continue;
        }

        /* Timer event received */
        current_wake_time = k_uptime_get();

        wake_count++;

        printk("\n[WAKE] Event %u\n",
               (unsigned int)wake_count);

        printk("[WAKE] Time: %lld ms\n",
               (long long)current_wake_time);

        printk("[WAKE] Interval: %lld ms\n",
               (long long)(current_wake_time -
                           previous_wake_time));

        previous_wake_time = current_wake_time;

        /*
         * Simulate a brief sensor-processing task.
         *
         * Busy-wait is used here only to model
         * approximately 5 ms of CPU activity.
         */
        processing_start = k_uptime_get();

        k_busy_wait(PROCESSING_TIME_US);

        processing_end = k_uptime_get();

        printk("[PROCESS] Simulated work complete\n");

        printk("[PROCESS] Duration: %lld ms\n",
               (long long)(processing_end -
                           processing_start));

        printk("[MAIN] Returning to event wait\n");

        /*
         * Next loop iteration blocks on semaphore
         * until the next timer event.
         */
    }

    return 0;
}
