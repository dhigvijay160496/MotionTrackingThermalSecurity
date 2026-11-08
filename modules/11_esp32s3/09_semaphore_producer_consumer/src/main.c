
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define STACK_SIZE        2048
#define THREAD_PRIORITY   5

#define PRODUCER_PERIOD_MS 1000
#define PROCESSING_TIME_MS 250

/* Initially unavailable: count = 0, maximum = 1 */
K_SEM_DEFINE(event_sem, 0, 1);

/* Producer thread: generates a simulated sensor event */
void producer_thread(void *arg1, void *arg2, void *arg3)
{
    uint32_t event_count = 0;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        k_msleep(PRODUCER_PERIOD_MS);

        event_count++;

        printk("[PRODUCER] Event=%u at %lld ms\n",
               (unsigned int)event_count,
               (long long)k_uptime_get());

        /* Notify the consumer */
        k_sem_give(&event_sem);
    }
}

/* Consumer thread: waits for the producer */
void consumer_thread(void *arg1, void *arg2, void *arg3)
{
    uint32_t processed_count = 0;
    int ret;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        printk("[CONSUMER] Waiting for event...\n");

        /* Block until a producer event arrives */
        ret = k_sem_take(&event_sem, K_FOREVER);

        if (ret == 0) {

            processed_count++;

            printk("[CONSUMER] Processing event=%u at %lld ms\n",
                   (unsigned int)processed_count,
                   (long long)k_uptime_get());

            /* Simulate 250 ms of sensor-data processing */
            k_msleep(PROCESSING_TIME_MS);

            printk("[CONSUMER] Processing complete at %lld ms\n",
                   (long long)k_uptime_get());
        }
    }
}

K_THREAD_DEFINE(producer_id,
                STACK_SIZE,
                producer_thread,
                NULL, NULL, NULL,
                THREAD_PRIORITY, 0, 0);

K_THREAD_DEFINE(consumer_id,
                STACK_SIZE,
                consumer_thread,
                NULL, NULL, NULL,
                THREAD_PRIORITY, 0, 0);

int main(void)
{
    printk("\n================================\n");
    printk("ESP32-S3 Semaphore Test\n");
    printk("Producer interval: 1000 ms\n");
    printk("Consumer processing: 250 ms\n");
    printk("================================\n");

    k_sleep(K_FOREVER);

    return 0;
}
