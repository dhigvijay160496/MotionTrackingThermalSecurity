
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* Thread configuration */
#define STACK_SIZE 1024

#define THREAD_A_PRIORITY 5
#define THREAD_B_PRIORITY 6

/* Thread intervals */
#define THREAD_A_INTERVAL_MS 500
#define THREAD_B_INTERVAL_MS 800

/* Shared variable accessed by both threads */
static int shared_counter = 0;

/*
 * Mutex protects the shared counter.
 * Only one thread can own it at a time.
 */
K_MUTEX_DEFINE(counter_mutex);

/* Thread A */
void thread_a(void *arg1, void *arg2, void *arg3)
{
    int local_count = 0;

    while (1) {

        k_msleep(THREAD_A_INTERVAL_MS);

        /* Acquire ownership of the mutex */
        k_mutex_lock(&counter_mutex, K_FOREVER);

        /* Critical section begins */
        local_count++;

        shared_counter++;

        printk("[THREAD A] Local=%d, Shared=%d, Time=%lld ms\n",
               local_count,
               shared_counter,
               (long long)k_uptime_get());

        /* Critical section ends */

        /* Release ownership */
        k_mutex_unlock(&counter_mutex);
    }
}

/* Thread B */
void thread_b(void *arg1, void *arg2, void *arg3)
{
    int local_count = 0;

    while (1) {

        k_msleep(THREAD_B_INTERVAL_MS);

        /* Acquire ownership of the mutex */
        k_mutex_lock(&counter_mutex, K_FOREVER);

        /* Critical section begins */
        local_count++;

        shared_counter++;

        printk("[THREAD B] Local=%d, Shared=%d, Time=%lld ms\n",
               local_count,
               shared_counter,
               (long long)k_uptime_get());

        /* Critical section ends */

        /* Release ownership */
        k_mutex_unlock(&counter_mutex);
    }
}

/* Create Thread A */
K_THREAD_DEFINE(
    thread_a_id,
    STACK_SIZE,
    thread_a,
    NULL, NULL, NULL,
    THREAD_A_PRIORITY,
    0,
    0
);

/* Create Thread B */
K_THREAD_DEFINE(
    thread_b_id,
    STACK_SIZE,
    thread_b,
    NULL, NULL, NULL,
    THREAD_B_PRIORITY,
    0,
    0
);

int main(void)
{
    printk("\n================================\n");
    printk("Zephyr Mutex Synchronization\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("Thread A interval: 500 ms\n");
    printk("Thread B interval: 800 ms\n");
    printk("Initial shared counter: %d\n", shared_counter);
    printk("Mutex protection enabled\n\n");

    /* Worker threads execute independently */
    k_sleep(K_FOREVER);

    return 0;
}
