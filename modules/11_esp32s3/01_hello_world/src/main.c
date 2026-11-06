
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define PRINT_INTERVAL_MS 1000

int main(void)
{
    uint32_t count = 0;

    printk("\n================================\n");
    printk("ESP32-S3 Zephyr RTOS - Hello World\n");
    printk("================================\n");

    while (1) {

        count++;

        printk("[ESP32-S3] Count = %u\n",
               (unsigned int)count);

        printk("[ESP32-S3] Uptime = %lld ms\n",
               (long long)k_uptime_get());

        k_msleep(PRINT_INTERVAL_MS);
    }

    return 0;
}
