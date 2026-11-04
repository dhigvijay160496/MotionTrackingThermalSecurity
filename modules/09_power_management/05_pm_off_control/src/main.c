
#include <zephyr/kernel.h>
#include <zephyr/pm/pm.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define WAKE_INTERVAL_MS 2000
#define PROCESSING_TIME_US 5000

/* Wake-up semaphore */
K_SEM_DEFINE(wake_sem, 0, 1);

/* PM state counters */
static atomic_t em1_entry_count;
static atomic_t em1_exit_count;

static atomic_t em2_entry_count;
static atomic_t em2_exit_count;

static atomic_t other_entry_count;
#if defined(CONFIG_PM)
/* Called before entering a selected PM state */
static void pm_state_entry_callback(enum pm_state state)
{
    if (state == PM_STATE_RUNTIME_IDLE) {

        atomic_inc(&em1_entry_count);

    } else if (state == PM_STATE_SUSPEND_TO_IDLE) {

        atomic_inc(&em2_entry_count);

    } else {

        atomic_inc(&other_entry_count);
    }
}

/* Called when leaving a selected PM state */
static void pm_state_exit_callback(enum pm_state state)
{
    if (state == PM_STATE_RUNTIME_IDLE) {

        atomic_inc(&em1_exit_count);

    } else if (state == PM_STATE_SUSPEND_TO_IDLE) {

        atomic_inc(&em2_exit_count);
    }
}

/* Register callbacks with Zephyr PM */
static struct pm_notifier pm_monitor = {
    .state_entry = pm_state_entry_callback,
    .state_exit = pm_state_exit_callback,
};
#endif
/* Kernel timer callback */
static void wake_timer_handler(struct k_timer *timer_id)
{
    (void)timer_id;

    k_sem_give(&wake_sem);
}

K_TIMER_DEFINE(wake_timer, wake_timer_handler, NULL);

int main(void)
{
    uint32_t wake_count = 0;

    int64_t previous_wake_time;
    int64_t current_wake_time;

    printk("\n================================\n");
    printk("Zephyr PM State Monitor\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    printk("System PM enabled\n");
    printk("Wake interval: 2000 ms\n");

#if defined(CONFIG_PM)
    pm_notifier_register(&pm_monitor);
    printk("PM notifier registered\n");
#else
    printk("PM notifier disabled\n");
#endif

    previous_wake_time = k_uptime_get();

    /* Start periodic wake-up timer */
    k_timer_start(
        &wake_timer,
        K_MSEC(WAKE_INTERVAL_MS),
        K_MSEC(WAKE_INTERVAL_MS)
    );

    while (1) {

        /* Block until the timer signals us */
        k_sem_take(&wake_sem, K_FOREVER);

        current_wake_time = k_uptime_get();
        wake_count++;

        printk("\n================================\n");

        printk("[WAKE] Event %u\n",
               (unsigned int)wake_count);

        printk("[WAKE] Interval: %lld ms\n",
               (long long)(current_wake_time -
                           previous_wake_time));

        previous_wake_time = current_wake_time;

        /* Simulated sensor processing */
        k_busy_wait(PROCESSING_TIME_US);

        printk("[PROCESS] Work completed\n");

        /* Display PM transition counters */
        printk("[PM] EM1 entries: %d\n",
               (int)atomic_get(&em1_entry_count));

        printk("[PM] EM1 exits:   %d\n",
               (int)atomic_get(&em1_exit_count));

        printk("[PM] EM2 entries: %d\n",
               (int)atomic_get(&em2_entry_count));

        printk("[PM] EM2 exits:   %d\n",
               (int)atomic_get(&em2_exit_count));

        printk("[PM] Other entries: %d\n",
               (int)atomic_get(&other_entry_count));

        printk("[MAIN] Returning to idle wait\n");
    }

    return 0;
}
