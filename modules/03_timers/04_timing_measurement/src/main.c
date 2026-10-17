
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Experiment configuration */
#define SLEEP_DELAY_MS 100
#define BUSY_DELAY_US 1000
#define TOTAL_TESTS 10

int main(void)
{
    uint32_t start_cycles;
    uint32_t end_cycles;
    uint32_t elapsed_cycles;
    uint32_t elapsed_us;

    int64_t start_ms;
    int64_t end_ms;

    printk("\nZephyr Timing Measurement Module\n");

    printk("System cycle frequency: %u Hz\n",
           sys_clock_hw_cycles_per_sec());

    /* Experiment 1: k_msleep() */
    printk("\nExperiment 1: Thread Sleep\n");

    for (int i = 0; i < TOTAL_TESTS; i++) {

        start_ms = k_uptime_get();
        start_cycles = k_cycle_get_32();

        k_msleep(SLEEP_DELAY_MS);

        end_cycles = k_cycle_get_32();
        end_ms = k_uptime_get();

        elapsed_cycles = end_cycles - start_cycles;
        elapsed_us = k_cyc_to_us_floor32(elapsed_cycles);

        printk("Test %d | Uptime: %lld ms | Cycles: %u | Time: %u us\n",
               i + 1,
               (long long)(end_ms - start_ms),
               elapsed_cycles,
               elapsed_us);
    }

    /* Experiment 2: k_busy_wait() */
    printk("\nExperiment 2: Busy Wait\n");

    for (int i = 0; i < TOTAL_TESTS; i++) {

        start_cycles = k_cycle_get_32();

        k_busy_wait(BUSY_DELAY_US);

        end_cycles = k_cycle_get_32();

        elapsed_cycles = end_cycles - start_cycles;
        elapsed_us = k_cyc_to_us_floor32(elapsed_cycles);

        printk("Test %d | Cycles: %u | Time: %u us\n",
               i + 1,
               elapsed_cycles,
               elapsed_us);
    }

    printk("\nTiming experiments completed\n");

    while (1) {
        k_msleep(1000);
    }

    return 0;
}
