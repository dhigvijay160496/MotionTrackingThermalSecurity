
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define TIMER_PERIOD_MS 2000

/* Semaphore: initial count = 0, maximum = 1 */
K_SEM_DEFINE(timer_sem, 0, 1);

/* Called when the kernel timer expires */
static void timer_expiry_callback(struct k_timer *timer)
{
    (void)timer;

    /* Signal the main thread */
    k_sem_give(&timer_sem);
}

/* Define and initialize the kernel timer */
K_TIMER_DEFINE(periodic_timer,
               timer_expiry_callback,
               NULL);

int main(void)
{
    uint32_t event_count = 0;

    int64_t previous_time;
    int64_t current_time;
    int64_t elapsed_time;

    printk("\n================================\n");
    printk("ESP32-S3 Kernel Timer Test\n");
    printk("Period: %d ms\n", TIMER_PERIOD_MS);
    printk("================================\n");

    previous_time = k_uptime_get();

    /* First expiry after 2 s; repeat every 2 s */
    k_timer_start(&periodic_timer,
                  K_MSEC(TIMER_PERIOD_MS),
                  K_MSEC(TIMER_PERIOD_MS));

    printk("Periodic timer started\n");

    while (1) {

        /* Block until the timer signals */
        k_sem_take(&timer_sem, K_FOREVER);

        current_time = k_uptime_get();
        elapsed_time = current_time - previous_time;

        event_count++;

        printk("\nTimer Event: %u\n",
               (unsigned int)event_count);

        printk("Uptime: %lld ms\n",
               (long long)current_time);

        printk("Elapsed: %lld ms\n",
               (long long)elapsed_time);

        previous_time = current_time;
    }

    return 0;
}
