
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* Thread configuration */
#define STACK_SIZE 1024

#define PRODUCER_PRIORITY 5
#define CONSUMER_PRIORITY 6

/* Event generation interval */
#define EVENT_INTERVAL_MS 1000

/*
 * Binary semaphore:
 * Initial count = 0 (no events pending)
 * Maximum count = 1
 */
K_SEM_DEFINE(event_sem, 0, 1);

/* Protect the shared UART console */
K_MUTEX_DEFINE(uart_mutex);

/* Producer thread */
void producer_thread(void *arg1,
                     void *arg2,
                     void *arg3)
{
    int event_count = 0;

    while (1) {

        /* Generate an event every second */
        k_msleep(EVENT_INTERVAL_MS);

        event_count++;

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[PRODUCER] Event %d generated at %lld ms\n",
               event_count,
               (long long)k_uptime_get());

        k_mutex_unlock(&uart_mutex);

        /*
         * Signal the consumer.
         * A waiting consumer becomes ready to run.
         */
        k_sem_give(&event_sem);
    }
}

/* Consumer thread */
void consumer_thread(void *arg1,
                     void *arg2,
                     void *arg3)
{
    int processed_count = 0;

    while (1) {

        /*
         * Wait until the producer signals us.
         * This blocks without busy-waiting.
         */
        k_sem_take(&event_sem, K_FOREVER);

        /* Execution continues after an event */
        processed_count++;

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[CONSUMER] Event %d processed at %lld ms\n",
               processed_count,
               (long long)k_uptime_get());

        k_mutex_unlock(&uart_mutex);
    }
}

/* Create the producer thread */
K_THREAD_DEFINE(
    producer_id,
    STACK_SIZE,
    producer_thread,
    NULL, NULL, NULL,
    PRODUCER_PRIORITY,
    0,
    0
);

/* Create the consumer thread */
K_THREAD_DEFINE(
    consumer_id,
    STACK_SIZE,
    consumer_thread,
    NULL, NULL, NULL,
    CONSUMER_PRIORITY,
    0,
    0
);

int main(void)
{
    printk("\n================================\n");
    printk("Zephyr Semaphore Synchronization\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("Producer interval: 1000 ms\n");
    printk("Consumer waiting for events...\n");

    /* Worker threads run independently */
    k_sleep(K_FOREVER);

    return 0;
}
