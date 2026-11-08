
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define WAKE_INTERVAL_MS   2000
#define PROCESSING_TIME_US 5000
#define LOG_EVERY_N_WAKES  5

K_SEM_DEFINE(wake_sem, 0, 1);

/* Timer callback: wake the application */
static void timer_callback(struct k_timer *timer)
{
    (void)timer;

    k_sem_give(&wake_sem);
}

K_TIMER_DEFINE(wake_timer, timer_callback, NULL);

int main(void)
{
    uint32_t wake_count = 0;
    int64_t previous_wake = 0;
    int64_t current_wake;
    int64_t processing_start;
    int64_t processing_end;
    int ret;

    printk("\n================================\n");
    printk("ESP32-S3 CPU Idle Baseline\n");
   printk("System PM: Enabled (requested)\n");
    printk("Wake interval: 2000 ms\n");
    printk("Processing workload: 5000 us\n");
    printk("================================\n");

    k_timer_start(&wake_timer,
                  K_MSEC(WAKE_INTERVAL_MS),
                  K_MSEC(WAKE_INTERVAL_MS));

    while (1) {

        /* Sleep until the timer signals us */
        ret = k_sem_take(&wake_sem, K_FOREVER);

        if (ret != 0) {
            continue;
        }

        current_wake = k_uptime_get();
        wake_count++;

        /* Simulate a short sensor-processing task */
        processing_start = k_uptime_get();

        k_busy_wait(PROCESSING_TIME_US);

        processing_end = k_uptime_get();

        /* Reduce UART printing activity */
        if (wake_count % LOG_EVERY_N_WAKES == 0) {

            printk("\nWake Count: %u\n",
                   (unsigned int)wake_count);

            printk("Uptime: %lld ms\n",
                   (long long)current_wake);

            printk("Wake Interval: %lld ms\n",
                   (long long)(current_wake - previous_wake));

            printk("Processing Time: %lld ms\n",
                   (long long)(processing_end - processing_start));

            printk("Returning to idle wait...\n");
        }

        previous_wake = current_wake;
    }

    return 0;
}
