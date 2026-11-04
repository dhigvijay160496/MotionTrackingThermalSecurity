
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#define WAKE_INTERVAL_MS 2000
#define PROCESSING_TIME_US 5000

/* Semaphore used to wake the main thread */
K_SEM_DEFINE(wake_sem, 0, 1);

/* Timer callback */
static void wake_timer_handler(struct k_timer *timer)
{
    (void)timer;

    k_sem_give(&wake_sem);
}

/* Periodic timer */
K_TIMER_DEFINE(wake_timer, wake_timer_handler, NULL);

int main(void)
{
    printk("\n================================\n");
    printk("Zephyr Silent Wake-Up Experiment\n");
    printk("System PM enabled\n");
    printk("Wake interval: 2000 ms\n");
    printk("Processing time: 5000 us\n");
    printk("================================\n");

    /* Start the periodic timer */
    k_timer_start(
        &wake_timer,
        K_MSEC(WAKE_INTERVAL_MS),
        K_MSEC(WAKE_INTERVAL_MS)
    );

    while (1) {

        /* Sleep until the next timer event */
        k_sem_take(&wake_sem, K_FOREVER);

        /* Perform 5 ms of simulated processing */
        k_busy_wait(PROCESSING_TIME_US);

        /*
         * No periodic UART printing.
         * Return immediately to waiting.
         */
    }

    return 0;
}
