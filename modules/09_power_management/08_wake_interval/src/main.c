
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define WAKE_INTERVAL_MS 5000

/* Semaphore for periodic wake-up */
K_SEM_DEFINE(wake_sem, 0, 1);

/*
 * Volatile counter prevents the compiler
 * from removing the wake-up operation.
 */
static volatile uint32_t wake_count = 0;

/* Timer callback */
static void wake_timer_handler(struct k_timer *timer)
{
    (void)timer;

    k_sem_give(&wake_sem);
}

/* Define periodic timer */
K_TIMER_DEFINE(wake_timer, wake_timer_handler, NULL);

int main(void)
{
    printk("\n================================\n");
    printk("Zephyr Timer-Only Power Test\n");
    printk("Board: EFR32MG24\n");
    printk("System PM enabled\n");
    printk("Wake interval: 2000 ms\n");
    printk("No simulated processing workload\n");
    printk("================================\n");

    /* Start the periodic timer */
    k_timer_start(
        &wake_timer,
        K_MSEC(WAKE_INTERVAL_MS),
        K_MSEC(WAKE_INTERVAL_MS)
    );

    while (1) {

        /* Block until timer expiration */
        k_sem_take(&wake_sem, K_FOREVER);

        /*
         * Minimal application work:
         * Increment the wake-up counter.
         */
        wake_count++;

        /*
         * Return to semaphore wait.
         * Zephyr can enter an idle power state.
         */
    }

    return 0;
}
