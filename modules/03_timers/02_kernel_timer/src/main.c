
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Timer configuration */
#define TIMER_PERIOD_MS 500
#define MAX_EVENTS 10

/* Semaphore to notify main thread */
K_SEM_DEFINE(timer_sem, 0, MAX_EVENTS);

/* Timer expiration callback */
static void timer_expiry_function(struct k_timer *timer)
{
    ARG_UNUSED(timer);

    /*
     * Signal the main thread.
     * Do not print inside timer callback.
     */
    k_sem_give(&timer_sem);
}

/* Define Zephyr kernel timer */
K_TIMER_DEFINE(my_timer, timer_expiry_function, NULL);

int main(void)
{
    int count = 0;
    int64_t start_time;
    int64_t current_time;
    int64_t elapsed_time;

    printk("\nZephyr Kernel Timer Module Starting...\n");

    /* Record start time */
    start_time = k_uptime_get();

    /* Start periodic timer */
    k_timer_start(&my_timer,
                  K_MSEC(TIMER_PERIOD_MS),
                  K_MSEC(TIMER_PERIOD_MS));

    printk("Periodic timer started: 500 ms\n");

    while (count < MAX_EVENTS) {

        /* Wait until timer expires */
        k_sem_take(&timer_sem, K_FOREVER);

        count++;

        /* Measure elapsed time */
        current_time = k_uptime_get();
        elapsed_time = current_time - start_time;

        printk("Timer Event: %d | Elapsed: %lld ms\n",
               count,
               (long long)elapsed_time);
    }

    /* Stop periodic timer */
    k_timer_stop(&my_timer);

    printk("-----------------------------\n");
    printk("Timer stopped\n");
    printk("Total events: %d\n", count);
    printk("-----------------------------\n");

    return 0;
}
