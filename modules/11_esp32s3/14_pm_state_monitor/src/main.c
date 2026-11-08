
#include <zephyr/kernel.h>
#include <zephyr/pm/pm.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define WAKE_INTERVAL_MS   2000
#define PROCESSING_TIME_US 5000
#define LOG_EVERY_N_WAKES  5

K_SEM_DEFINE(wake_sem, 0, 1);

/* PM transition counters */
static atomic_t pm_entry_count = ATOMIC_INIT(0);
static atomic_t pm_exit_count = ATOMIC_INIT(0);
static atomic_t standby_entry_count = ATOMIC_INIT(0);

/* Called before entering a selected power state */
static void pm_entry_callback(enum pm_state state)
{
    atomic_inc(&pm_entry_count);

    if (state == PM_STATE_STANDBY) {
        atomic_inc(&standby_entry_count);
    }
}

/* Called after leaving a selected power state */
static void pm_exit_callback(enum pm_state state)
{
    (void)state;

    atomic_inc(&pm_exit_count);
}

/* Register callbacks with Zephyr PM */
static struct pm_notifier pm_monitor = {
    .state_entry = pm_entry_callback,
    .state_exit = pm_exit_callback,
};

/* Timer callback */
static void timer_callback(struct k_timer *timer)
{
    (void)timer;
    k_sem_give(&wake_sem);
}

K_TIMER_DEFINE(wake_timer, timer_callback, NULL);

int main(void)
{
    uint32_t wake_count = 0;
    int64_t previous_wake = 0;
    int64_t current_wake;
    int ret;

    printk("\n================================\n");
    printk("ESP32-S3 PM State Monitor\n");
    printk("System PM: Enabled\n");
    printk("Wake interval: 2000 ms\n");
    printk("Processing workload: 5000 us\n");
    printk("================================\n");

    /* Start monitoring PM transitions */
    pm_notifier_register(&pm_monitor);

    printk("PM notifier registered\n");

    k_timer_start(&wake_timer,
                  K_MSEC(WAKE_INTERVAL_MS),
                  K_MSEC(WAKE_INTERVAL_MS));

    while (1) {

        ret = k_sem_take(&wake_sem, K_FOREVER);

        if (ret != 0) {
            continue;
        }

        current_wake = k_uptime_get();
        wake_count++;

        /* Simulate sensor processing */
        k_busy_wait(PROCESSING_TIME_US);

        if (wake_count % LOG_EVERY_N_WAKES == 0) {

            printk("\nWake Count: %u\n",
                   (unsigned int)wake_count);

            printk("Uptime: %lld ms\n",
                   (long long)current_wake);

            printk("Wake Interval: %lld ms\n",
                   (long long)(current_wake -
                               previous_wake));

            printk("PM Entries: %d\n",
                   (int)atomic_get(&pm_entry_count));

            printk("PM Exits: %d\n",
                   (int)atomic_get(&pm_exit_count));

            printk("Standby Entries: %d\n",
                   (int)atomic_get(&standby_entry_count));

            printk("Returning to idle wait...\n");
        }

        previous_wake = current_wake;
    }

    return 0;
}
