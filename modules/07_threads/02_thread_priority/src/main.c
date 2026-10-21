
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* Thread configuration */
#define STACK_SIZE 1024

#define HIGH_PRIORITY 5
#define LOW_PRIORITY  7

/* Thread timing */
#define HIGH_INTERVAL_MS 500
#define LOW_WORK_TIME_US 2000000

/* Mutex protects UART console output */
K_MUTEX_DEFINE(uart_mutex);

/* High-priority thread */
void high_priority_thread(void *arg1,
                          void *arg2,
                          void *arg3)
{
    int count = 0;

    while (1) {

        k_msleep(HIGH_INTERVAL_MS);

        count++;

        /* Acquire mutex before printing */
        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[HIGH] Count=%d, Uptime=%lld ms\n",
               count,
               (long long)k_uptime_get());

        /* Release mutex */
        k_mutex_unlock(&uart_mutex);
    }
}

/* Low-priority thread */
void low_priority_thread(void *arg1,
                         void *arg2,
                         void *arg3)
{
    int count = 0;

    while (1) {

        count++;

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[LOW] Work %d started at %lld ms\n",
               count,
               (long long)k_uptime_get());

        k_mutex_unlock(&uart_mutex);

        /*
         * Simulate 2 seconds of CPU-intensive work.
         * This thread remains runnable during busy-wait.
         */
        k_busy_wait(LOW_WORK_TIME_US);

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[LOW] Work %d finished at %lld ms\n",
               count,
               (long long)k_uptime_get());

        k_mutex_unlock(&uart_mutex);

        /* Briefly sleep before restarting */
        k_msleep(100);
    }
}

/* Define threads statically */
K_THREAD_DEFINE(
    high_thread_id,
    STACK_SIZE,
    high_priority_thread,
    NULL, NULL, NULL,
    HIGH_PRIORITY,
    0,
    0
);

K_THREAD_DEFINE(
    low_thread_id,
    STACK_SIZE,
    low_priority_thread,
    NULL, NULL, NULL,
    LOW_PRIORITY,
    0,
    0
);

int main(void)
{
    printk("\n================================\n");
    printk("Zephyr Thread Priority Test\n");
    printk("================================\n");

    printk("HIGH thread priority: %d\n",
           HIGH_PRIORITY);

    printk("LOW thread priority: %d\n",
           LOW_PRIORITY);

    printk("UART mutex enabled\n");

    k_sleep(K_FOREVER);

    return 0;
}
