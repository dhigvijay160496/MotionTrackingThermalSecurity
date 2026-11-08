
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define STACK_SIZE          2048
#define THREAD_PRIORITY     5

#define THREAD_A_PERIOD_MS  1000
#define THREAD_B_PERIOD_MS  1500

/* Shared variable accessed by both threads */
static uint32_t shared_counter = 0;

/* Create and initialize the mutex */
K_MUTEX_DEFINE(counter_mutex);

/* Thread A */
void thread_a_entry(void *arg1, void *arg2, void *arg3)
{
    int ret;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        k_msleep(THREAD_A_PERIOD_MS);

        /* Request exclusive access */
        ret = k_mutex_lock(&counter_mutex, K_FOREVER);

        if (ret == 0) {

            shared_counter++;

            printk("[THREAD A] Counter=%u Uptime=%lld ms\n",
                   (unsigned int)shared_counter,
                   (long long)k_uptime_get());

            /* Release the shared resource */
            k_mutex_unlock(&counter_mutex);
        }
    }
}

/* Thread B */
void thread_b_entry(void *arg1, void *arg2, void *arg3)
{
    int ret;

    (void)arg1;
    (void)arg2;
    (void)arg3;

    while (1) {

        k_msleep(THREAD_B_PERIOD_MS);

        /* Request exclusive access */
        ret = k_mutex_lock(&counter_mutex, K_FOREVER);

        if (ret == 0) {

            shared_counter++;

            printk("[THREAD B] Counter=%u Uptime=%lld ms\n",
                   (unsigned int)shared_counter,
                   (long long)k_uptime_get());

            /* Release the shared resource */
            k_mutex_unlock(&counter_mutex);
        }
    }
}

K_THREAD_DEFINE(thread_a_id,
                STACK_SIZE,
                thread_a_entry,
                NULL, NULL, NULL,
                THREAD_PRIORITY, 0, 0);

K_THREAD_DEFINE(thread_b_id,
                STACK_SIZE,
                thread_b_entry,
                NULL, NULL, NULL,
                THREAD_PRIORITY, 0, 0);

int main(void)
{
    printk("\n================================\n");
    printk("ESP32-S3 Mutex Shared Counter Test\n");
    printk("Thread A: 1000 ms\n");
    printk("Thread B: 1500 ms\n");
    printk("================================\n");

    k_sleep(K_FOREVER);

    return 0;
}
