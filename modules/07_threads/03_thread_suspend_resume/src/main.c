
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* Thread configuration */
#define STACK_SIZE 1024
#define WORKER_PRIORITY 5

/* Timing configuration */
#define WORKER_INTERVAL_MS 500
#define RUN_DURATION_MS 2000
#define SUSPEND_DURATION_MS 2000

/* Worker thread */
void worker_thread(void *arg1,
                   void *arg2,
                   void *arg3)
{
    int count = 0;

    printk("[WORKER] Thread started\n");

    while (1) {

        count++;

        printk("[WORKER] Count=%d, Uptime=%lld ms\n",
               count,
               (long long)k_uptime_get());

        /* Sleep between executions */
        k_msleep(WORKER_INTERVAL_MS);
    }
}

/* Create worker thread statically */
K_THREAD_DEFINE(
    worker_thread_id,
    STACK_SIZE,
    worker_thread,
    NULL, NULL, NULL,
    WORKER_PRIORITY,
    0,
    0
);

int main(void)
{
    int cycle = 0;

    printk("\n================================\n");
    printk("Zephyr Thread Suspend/Resume\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    while (1) {

        cycle++;

        printk("\n[MAIN] Cycle %d\n", cycle);
        printk("[MAIN] Worker running for 2 seconds\n");

        /* Allow worker to execute normally */
        k_msleep(RUN_DURATION_MS);

        /* Suspend worker thread */
        k_thread_suspend(worker_thread_id);

        printk("\n[MAIN] Worker SUSPENDED at %lld ms\n",
               (long long)k_uptime_get());

        /*
         * Worker cannot execute while suspended,
         * even if its sleep timer expires.
         */
        k_msleep(SUSPEND_DURATION_MS);

        /* Resume worker thread */
        printk("\n[MAIN] Resuming worker at %lld ms\n",
               (long long)k_uptime_get());

        k_thread_resume(worker_thread_id);
    }

    return 0;
}
