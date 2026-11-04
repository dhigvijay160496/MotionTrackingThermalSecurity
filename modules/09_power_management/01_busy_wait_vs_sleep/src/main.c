
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <stdint.h>

/* Thread configuration */
#define STACK_SIZE 1024
#define HEARTBEAT_PRIORITY 5

/* Test intervals */
#define TEST_DURATION_MS 2000
#define HEARTBEAT_INTERVAL_MS 250

/* Protect console output */
K_MUTEX_DEFINE(uart_mutex);

/*
 * Heartbeat thread
 *
 * This thread runs every 250 ms whenever
 * the scheduler allows it to execute.
 */
void heartbeat_thread(void *arg1,
                      void *arg2,
                      void *arg3)
{
    uint32_t count = 0;

    while (1) {

        k_msleep(HEARTBEAT_INTERVAL_MS);

        count++;

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[HEARTBEAT] Count=%u, Time=%lld ms\n",
               (unsigned int)count,
               (long long)k_uptime_get());

        k_mutex_unlock(&uart_mutex);
    }
}

/* Define heartbeat thread */
K_THREAD_DEFINE(
    heartbeat_id,
    STACK_SIZE,
    heartbeat_thread,
    NULL, NULL, NULL,
    HEARTBEAT_PRIORITY,
    0,
    0
);

int main(void)
{
    int cycle = 0;

    int64_t start_time;
    int64_t end_time;

    printk("\n================================\n");
    printk("Zephyr Power Management - Module 09.1\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("Heartbeat interval: 250 ms\n");
    printk("Test duration: 2000 ms\n\n");

    /*
     * Main thread normally has a higher priority
     * than our heartbeat thread.
     */

    while (1) {

        cycle++;

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("\n================================\n");
        printk("TEST CYCLE %d\n", cycle);
        printk("================================\n");

        printk("\n[TEST A] BUSY-WAIT START\n");

        k_mutex_unlock(&uart_mutex);

        start_time = k_uptime_get();

        /*
         * Busy-wait for 2 seconds.
         *
         * Main thread remains running.
         */
        k_busy_wait(TEST_DURATION_MS * 1000);

        end_time = k_uptime_get();

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[TEST A] BUSY-WAIT END\n");
        printk("[TEST A] Duration: %lld ms\n",
               (long long)(end_time - start_time));

        printk("\n[TEST B] SLEEP START\n");

        k_mutex_unlock(&uart_mutex);

        start_time = k_uptime_get();

        /*
         * Main thread sleeps for 2 seconds.
         *
         * Heartbeat thread may run while
         * the main thread is sleeping.
         */
        k_msleep(TEST_DURATION_MS);

        end_time = k_uptime_get();

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[TEST B] SLEEP END\n");
        printk("[TEST B] Duration: %lld ms\n",
               (long long)(end_time - start_time));

        printk("\nCycle %d complete\n", cycle);

        k_mutex_unlock(&uart_mutex);

        /* Allow a short gap before repeating */
        k_msleep(1000);
    }

    return 0;
}
