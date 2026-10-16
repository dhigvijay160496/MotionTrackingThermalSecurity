
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Timing configuration */
#define DELAY_MS       100
#define TOTAL_CYCLES   10

int main(void)
{
    int64_t start_time;
    int64_t end_time;
    int64_t elapsed_time;

    int counter = 0;

    printk("\nZephyr Kernel Timing Module Starting...\n");

    /* Record system uptime */
    start_time = k_uptime_get();

    printk("Initial system uptime: %lld ms\n",
           (long long)start_time);

    while (1) {

        /* Reset timing measurement */
        start_time = k_uptime_get();

        printk("\nStarting timing experiment...\n");

        /* Execute 10 delay cycles */
        for (int i = 0; i < TOTAL_CYCLES; i++) {

            counter++;

            printk("Cycle: %d | Counter: %d\n",
                   i + 1, counter);

            /* Suspend the thread for 100 ms */
            k_msleep(DELAY_MS);
        }

        /* Record ending system uptime */
        end_time = k_uptime_get();

        /* Calculate elapsed time */
        elapsed_time = end_time - start_time;

        printk("-----------------------------\n");
        printk("Expected time: 1000 ms\n");

        printk("Measured time: %lld ms\n",
               (long long)elapsed_time);

        printk("Total counter: %d\n", counter);

        printk("-----------------------------\n");

        /* Wait 2 seconds before repeating */
        k_msleep(2000);
    }

    return 0;
}
