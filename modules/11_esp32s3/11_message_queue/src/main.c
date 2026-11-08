
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define STACK_SIZE          2048
#define THREAD_PRIORITY     5

#define PRODUCER_PERIOD_MS  500
#define CONSUMER_WORK_MS    1200

#define QUEUE_CAPACITY      4

/* Data transferred between threads */
struct sensor_message {
    uint32_t sequence;
    uint32_t value;
    uint32_t timestamp_ms;
};

/* Queue stores four complete structures */
K_MSGQ_DEFINE(sensor_queue,
              sizeof(struct sensor_message),
              QUEUE_CAPACITY,
              4);

/* Producer thread */
void producer_thread(void *arg1, void *arg2, void *arg3)
{
    struct sensor_message message;
    uint32_t sequence = 0;
    int ret;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        k_msleep(PRODUCER_PERIOD_MS);

        sequence++;

        /* Create simulated sensor data */
        message.sequence = sequence;
        message.value = 100 + sequence;
        message.timestamp_ms = k_uptime_get_32();

        /* Try to place a complete message in the queue */
        ret = k_msgq_put(&sensor_queue,
                         &message,
                         K_NO_WAIT);

        if (ret == 0) {

            printk("[PRODUCER] Sent=%u Value=%u Queue=%u\n",
                   (unsigned int)message.sequence,
                   (unsigned int)message.value,
                   (unsigned int)k_msgq_num_used_get(&sensor_queue));

        } else {

            printk("[PRODUCER] DROP=%u Queue full\n",
                   (unsigned int)message.sequence);
        }
    }
}

/* Consumer thread */
void consumer_thread(void *arg1, void *arg2, void *arg3)
{
    struct sensor_message received;
    int ret;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        /* Wait for an available message */
        ret = k_msgq_get(&sensor_queue,
                         &received,
                         K_FOREVER);

        if (ret == 0) {

            printk("[CONSUMER] Received=%u Value=%u "
                   "Created=%u ms\n",
                   (unsigned int)received.sequence,
                   (unsigned int)received.value,
                   (unsigned int)received.timestamp_ms);

            /* Simulate slow data processing */
            k_msleep(CONSUMER_WORK_MS);

            printk("[CONSUMER] Completed=%u at %u ms\n",
                   (unsigned int)received.sequence,
                   (unsigned int)k_uptime_get_32());
        }
    }
}

/* Start both threads */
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
    printk("ESP32-S3 Message Queue Test\n");
    printk("Producer: 500 ms\n");
    printk("Consumer: 1200 ms\n");
    printk("Queue capacity: 4 messages\n");
    printk("================================\n");

    k_sleep(K_FOREVER);

    return 0;
}
