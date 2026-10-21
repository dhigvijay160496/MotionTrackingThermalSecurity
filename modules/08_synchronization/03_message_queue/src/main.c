
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Thread configuration */
#define STACK_SIZE 1024

#define PRODUCER_PRIORITY 5
#define CONSUMER_PRIORITY 6

/* Thread timing */
#define PRODUCER_INTERVAL_MS 1000
#define CONSUMER_PROCESS_TIME_MS 1500

/* Maximum number of pending messages */
#define QUEUE_CAPACITY 4

/*
 * Message structure.
 *
 * Each message contains:
 * 1. Sequence number
 * 2. Simulated distance in millimeters
 * 3. Time when the measurement was generated
 */
struct distance_message {
    uint32_t sequence;
    int32_t distance_mm;
    int64_t timestamp_ms;
};

/*
 * Define a message queue.
 *
 * Each entry stores one distance_message structure.
 * The queue holds up to four entries.
 */
K_MSGQ_DEFINE(
    distance_msgq,
    sizeof(struct distance_message),
    QUEUE_CAPACITY,
    4
);

/* Protect COM3 output */
K_MUTEX_DEFINE(uart_mutex);

/* Producer thread */
void producer_thread(void *arg1,
                     void *arg2,
                     void *arg3)
{
    uint32_t sequence = 0;
    uint32_t dropped = 0;

    struct distance_message message;

    while (1) {

        k_msleep(PRODUCER_INTERVAL_MS);

        sequence++;

        /* Generate simulated distance data */
        message.sequence = sequence;

        message.distance_mm =
            200 + ((sequence % 10) * 20);

        message.timestamp_ms = k_uptime_get();

        /*
         * Attempt to place the message into the queue.
         *
         * K_NO_WAIT means:
         * Do not wait if the queue is full.
         */
        int ret = k_msgq_put(
            &distance_msgq,
            &message,
            K_NO_WAIT
        );

        k_mutex_lock(&uart_mutex, K_FOREVER);

        if (ret == 0) {

            printk("[PRODUCER] Sent #%u | Distance=%ld mm\n",
                   (unsigned int)message.sequence,
                   (long)message.distance_mm);

        } else {

            dropped++;

            printk("[PRODUCER] Queue FULL! "
                   "Dropped #%u | Total dropped=%u\n",
                   (unsigned int)message.sequence,
                   (unsigned int)dropped);
        }

        k_mutex_unlock(&uart_mutex);
    }
}

/* Consumer thread */
void consumer_thread(void *arg1,
                     void *arg2,
                     void *arg3)
{
    struct distance_message received;

    while (1) {

        /*
         * Wait for a message.
         *
         * K_FOREVER blocks this thread until
         * a message becomes available.
         */
        int ret = k_msgq_get(
            &distance_msgq,
            &received,
            K_FOREVER
        );

        if (ret == 0) {

            int64_t processing_time = k_uptime_get();

            int64_t queue_delay =
                processing_time - received.timestamp_ms;

            k_mutex_lock(&uart_mutex, K_FOREVER);

            printk("[CONSUMER] Received #%u | "
                   "Distance=%ld mm | Queue delay=%lld ms\n",
                   (unsigned int)received.sequence,
                   (long)received.distance_mm,
                   (long long)queue_delay);

            k_mutex_unlock(&uart_mutex);

            /*
             * Simulate a slower processing task.
             */
            k_msleep(CONSUMER_PROCESS_TIME_MS);
        }
    }
}

/* Producer thread definition */
K_THREAD_DEFINE(
    producer_id,
    STACK_SIZE,
    producer_thread,
    NULL, NULL, NULL,
    PRODUCER_PRIORITY,
    0,
    0
);

/* Consumer thread definition */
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
    printk("Zephyr Message Queue Demo\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("Producer interval: 1000 ms\n");
    printk("Consumer processing: 1500 ms\n");
    printk("Message queue capacity: 4\n\n");

    k_sleep(K_FOREVER);

    return 0;
}
