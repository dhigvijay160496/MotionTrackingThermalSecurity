
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/counter.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Hardware counter configuration */
#define COUNTER_NODE DT_NODELABEL(timer1_counter)
#define ALARM_TIME_US 1000000U
#define ALARM_CHANNEL 0

/* Get TIMER1 counter device */
static const struct device *counter_dev =
    DEVICE_DT_GET(COUNTER_NODE);

/* Semaphore for hardware alarm notification */
K_SEM_DEFINE(alarm_sem, 0, 1);

/* Hardware counter alarm callback */
static void alarm_callback(const struct device *dev,
                           uint8_t channel,
                           uint32_t ticks,
                           void *user_data)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(channel);
    ARG_UNUSED(ticks);
    ARG_UNUSED(user_data);

    /* Notify main thread */
    k_sem_give(&alarm_sem);
}

int main(void)
{
    int ret;

    uint32_t frequency;
    uint32_t start_ticks;
    uint32_t end_ticks;
    uint32_t elapsed_ticks;

    uint64_t elapsed_us;

    printk("\nZephyr Hardware Counter Module Starting...\n");

    /* Check whether TIMER1 counter is ready */
    if (!device_is_ready(counter_dev)) {
        printk("Error: TIMER1 counter not ready\n");
        return 0;
    }

    /* Read hardware counter frequency */
    frequency = counter_get_frequency(counter_dev);

    printk("TIMER1 frequency: %u Hz\n", frequency);

    if (frequency == 0) {
        printk("Error: Invalid counter frequency\n");
        return 0;
    }

    if (counter_get_num_of_channels(counter_dev) == 0) {
        printk("Error: No counter alarm channels available\n");
        return 0;
    }

    /* Start hardware counter */
    ret = counter_start(counter_dev);

    if (ret < 0) {
        printk("Error starting counter: %d\n", ret);
        return 0;
    }

    printk("TIMER1 started successfully\n");

    /* Record initial counter value */
    ret = counter_get_value(counter_dev, &start_ticks);

    if (ret < 0) {
        printk("Error reading initial count: %d\n", ret);
        counter_stop(counter_dev);
        return 0;
    }

    printk("Initial counter value: %u\n", start_ticks);

    /* Configure a relative one-second alarm */
    struct counter_alarm_cfg alarm_cfg = {
        .callback = alarm_callback,
        .ticks = counter_us_to_ticks(counter_dev, ALARM_TIME_US),
        .flags = 0,
        .user_data = NULL
    };

    /* Configure alarm on channel 0 */
    ret = counter_set_channel_alarm(counter_dev,
                                    ALARM_CHANNEL,
                                    &alarm_cfg);

    if (ret < 0) {
        printk("Error configuring counter alarm: %d\n", ret);
        counter_stop(counter_dev);
        return 0;
    }

    printk("Hardware alarm configured for 1000 ms\n");
    printk("Waiting for hardware counter alarm...\n");

    /* Sleep until alarm callback signals the semaphore */
    ret = k_sem_take(&alarm_sem, K_SECONDS(3));

    if (ret < 0) {
        printk("Error: Hardware alarm timeout\n");
        counter_stop(counter_dev);
        return 0;
    }

    printk("Hardware counter alarm triggered!\n");

    /* Read final counter value */
    ret = counter_get_value(counter_dev, &end_ticks);

    if (ret < 0) {
        printk("Error reading final count: %d\n", ret);
        counter_stop(counter_dev);
        return 0;
    }

    /* Calculate elapsed hardware ticks */
    elapsed_ticks = end_ticks - start_ticks;

    /* Convert ticks into microseconds */
    elapsed_us = counter_ticks_to_us(counter_dev,
                                      elapsed_ticks);

    printk("-----------------------------\n");
    printk("Initial ticks: %u\n", start_ticks);
    printk("Final ticks: %u\n", end_ticks);
    printk("Elapsed ticks: %u\n", elapsed_ticks);
    printk("Elapsed time: %llu us\n",
           (unsigned long long)elapsed_us);
    printk("-----------------------------\n");

    /* Stop hardware counter */
    counter_stop(counter_dev);

    printk("TIMER1 stopped successfully\n");

    return 0;
}
