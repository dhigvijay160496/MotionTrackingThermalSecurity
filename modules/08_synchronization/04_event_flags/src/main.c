
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include <stdint.h>

/* Thread configuration */
#define STACK_SIZE 1024

#define PRODUCER_PRIORITY 5
#define CONSUMER_PRIORITY 6

/* Timing */
#define EVENT_INTERVAL_MS 1000

/* Individual event flags */
#define EVENT_THERMAL_READY  BIT(0)
#define EVENT_DISTANCE_READY BIT(1)

/* Mask containing both events */
#define EVENT_MASK (EVENT_THERMAL_READY | EVENT_DISTANCE_READY)

/* Define and initialize the event object */
K_EVENT_DEFINE(sensor_events);

/* Prevent overlapping UART output */
K_MUTEX_DEFINE(uart_mutex);

/* Simulated sensor event producer */
void producer_thread(void *arg1,
                     void *arg2,
                     void *arg3)
{
    uint32_t cycle = 0;

    while (1) {

        k_msleep(EVENT_INTERVAL_MS);

        cycle++;

        /* Thermal event happens every second */
        uint32_t flags = EVENT_THERMAL_READY;

        /* Distance event happens every third cycle */
        if ((cycle % 3U) == 0U) {
            flags |= EVENT_DISTANCE_READY;
        }

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[PRODUCER] Cycle=%u, Flags=0x%02X\n",
               (unsigned int)cycle,
               (unsigned int)flags);

        k_mutex_unlock(&uart_mutex);

        /* Notify the consumer */
        k_event_post(&sensor_events, flags);
    }
}

/* Event consumer */
void consumer_thread(void *arg1,
                     void *arg2,
                     void *arg3)
{
    while (1) {

        /*
         * Block until at least one requested event arrives.
         *
         * false = do not clear existing flags before waiting.
         * K_FOREVER = wait indefinitely.
         *
         * The safe API atomically removes received flags.
         */
        uint32_t received = k_event_wait_safe(
            &sensor_events,
            EVENT_MASK,
            false,
            K_FOREVER
        );

        k_mutex_lock(&uart_mutex, K_FOREVER);

        printk("[CONSUMER] Received flags: 0x%02X\n",
               (unsigned int)received);

        if ((received & EVENT_THERMAL_READY) != 0U) {
            printk("           Thermal data READY\n");
        }

        if ((received & EVENT_DISTANCE_READY) != 0U) {
            printk("           Distance data READY\n");
        }

        printk("\n");

        k_mutex_unlock(&uart_mutex);
    }
}

/* Define both threads */
K_THREAD_DEFINE(
    producer_id,
    STACK_SIZE,
    producer_thread,
    NULL, NULL, NULL,
    PRODUCER_PRIORITY,
    0,
    0
);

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
    printk("Zephyr Event Flags Demo\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("Thermal event: Every 1 second\n");
    printk("Distance event: Every 3 seconds\n");
    printk("Waiting for events...\n\n");

    k_sleep(K_FOREVER);

    return 0;
}
