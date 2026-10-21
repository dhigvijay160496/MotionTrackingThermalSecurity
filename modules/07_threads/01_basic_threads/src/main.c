
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* Stack size for both threads */
#define THREAD_STACK_SIZE 1024

/* Thread priorities */
#define THREAD_A_PRIORITY 5
#define THREAD_B_PRIORITY 7

/* Thread execution intervals */
#define THREAD_A_DELAY_MS 500
#define THREAD_B_DELAY_MS 1000

/* Allocate memory for thread stacks */
K_THREAD_STACK_DEFINE(thread_a_stack, THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(thread_b_stack, THREAD_STACK_SIZE);

/* Thread control structures */
static struct k_thread thread_a_data;
static struct k_thread thread_b_data;

/* Thread A function */
void thread_a_function(void *arg1, void *arg2, void *arg3)
{
    int count = 0;

    printk("Thread A started\n");

    while (1) {

        count++;

        printk("[Thread A] Count = %d, Uptime = %lld ms\n",
               count,
               (long long)k_uptime_get());

        /* Put Thread A to sleep for 500 ms */
        k_msleep(THREAD_A_DELAY_MS);
    }
}

/* Thread B function */
void thread_b_function(void *arg1, void *arg2, void *arg3)
{
    int count = 0;

    printk("Thread B started\n");

    while (1) {

        count++;

        printk("[Thread B] Count = %d, Uptime = %lld ms\n",
               count,
               (long long)k_uptime_get());

        /* Put Thread B to sleep for 1000 ms */
        k_msleep(THREAD_B_DELAY_MS);
    }
}

int main(void)
{
    printk("\n================================\n");
    printk("Zephyr Multithreading Module\n");
    printk("Board: EFR32MG24\n");
    printk("================================\n");

    /* Create Thread A */
    k_thread_create(
        &thread_a_data,
        thread_a_stack,
        K_THREAD_STACK_SIZEOF(thread_a_stack),
        thread_a_function,
        NULL, NULL, NULL,
        THREAD_A_PRIORITY,
        0,
        K_NO_WAIT
    );

    printk("Thread A created successfully\n");

    /* Create Thread B */
    k_thread_create(
        &thread_b_data,
        thread_b_stack,
        K_THREAD_STACK_SIZEOF(thread_b_stack),
        thread_b_function,
        NULL, NULL, NULL,
        THREAD_B_PRIORITY,
        0,
        K_NO_WAIT
    );

    printk("Thread B created successfully\n");

    printk("Main thread initialization complete\n");

    /* Main thread sleeps; workers continue */
    k_sleep(K_FOREVER);

    return 0;
}
