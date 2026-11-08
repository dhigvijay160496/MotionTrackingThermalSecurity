
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define STACK_SIZE          2048

#define HIGH_PRIORITY       3
#define LOW_PRIORITY        8

#define HIGH_DELAY_MS       200
#define LOW_BUSY_US         800000
#define CYCLE_DELAY_MS      1200

/* Signal from low-priority thread to high-priority thread */
K_SEM_DEFINE(high_thread_sem, 0, 1);

/* High-priority worker */
void high_thread_entry(void *arg1, void *arg2, void *arg3)
{
    uint32_t count = 0;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        /* Wait until low-priority thread begins a cycle */
        k_sem_take(&high_thread_sem, K_FOREVER);

        /* Become ready 200 ms into low-priority work */
        k_msleep(HIGH_DELAY_MS);

        count++;

        printk("[HIGH P3] Event=%u Uptime=%lld ms\n",
               (unsigned int)count,
               (long long)k_uptime_get());
    }
}

/* Low-priority worker */
void low_thread_entry(void *arg1, void *arg2, void *arg3)
{
    uint32_t cycle = 0;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        cycle++;

        printk("\n[LOW P8] Cycle=%u START at %lld ms\n",
               (unsigned int)cycle,
               (long long)k_uptime_get());

        /* Wake the high-priority thread */
        k_sem_give(&high_thread_sem);

        /* Perform CPU-bound work for approximately 800 ms */
        k_busy_wait(LOW_BUSY_US);

        printk("[LOW P8] Cycle=%u END at %lld ms\n",
               (unsigned int)cycle,
               (long long)k_uptime_get());

        /* Allow time before beginning the next cycle */
        k_msleep(CYCLE_DELAY_MS);
    }
}

/* Create both threads */
K_THREAD_DEFINE(high_thread_id,
                STACK_SIZE,
                high_thread_entry,
                NULL, NULL, NULL,
                HIGH_PRIORITY, 0, 0);

K_THREAD_DEFINE(low_thread_id,
                STACK_SIZE,
                low_thread_entry,
                NULL, NULL, NULL,
                LOW_PRIORITY, 0, 0);

int main(void)
{
    printk("\n================================\n");
    printk("ESP32-S3 Thread Priority Test\n");
    printk("HIGH priority: 3\n");
    printk("LOW priority: 8\n");
    printk("================================\n");

    /* Main thread remains inactive */
    k_sleep(K_FOREVER);

    return 0;
}
