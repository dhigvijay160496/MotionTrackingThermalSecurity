
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define THREAD_STACK_SIZE 2048
#define THREAD_PRIORITY   5

#define THREAD_A_PERIOD_MS 1000
#define THREAD_B_PERIOD_MS 2000

/* Thread A: executes every 1 second */
void thread_a_entry(void *arg1, void *arg2, void *arg3)
{
    uint32_t count = 0;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        k_msleep(THREAD_A_PERIOD_MS);

        count++;

        printk("[THREAD A] Count=%u Uptime=%lld ms\n",
               (unsigned int)count,
               (long long)k_uptime_get());
    }
}

/* Thread B: executes every 2 seconds */
void thread_b_entry(void *arg1, void *arg2, void *arg3)
{
    uint32_t count = 0;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        k_msleep(THREAD_B_PERIOD_MS);

        count++;

        printk("[THREAD B] Count=%u Uptime=%lld ms\n",
               (unsigned int)count,
               (long long)k_uptime_get());
    }
}

/* Create two independent Zephyr threads */
K_THREAD_DEFINE(thread_a_id,
                THREAD_STACK_SIZE,
                thread_a_entry,
                NULL, NULL, NULL,
                THREAD_PRIORITY,
                0,
                0);

K_THREAD_DEFINE(thread_b_id,
                THREAD_STACK_SIZE,
                thread_b_entry,
                NULL, NULL, NULL,
                THREAD_PRIORITY,
                0,
                0);

int main(void)
{
    printk("\n================================\n");
    printk("ESP32-S3 Multithreading Test\n");
    printk("Thread A: 1000 ms\n");
    printk("Thread B: 2000 ms\n");
    printk("================================\n");

    while (1) {

        k_msleep(5000);

        printk("[MAIN] Application alive: %lld ms\n",
               (long long)k_uptime_get());
    }

    return 0;
}
