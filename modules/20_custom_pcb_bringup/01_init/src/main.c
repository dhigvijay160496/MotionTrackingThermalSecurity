#include <zephyr/kernel.h>
#include <stdint.h>

// Counter used to verify firmware execution
volatile uint32_t bringup_counter = 0;

int main(void)
{
    while (1)
    {
        // Increment the counter once every second
        bringup_counter = bringup_counter + 1;

        k_msleep(1000);
    }

    return 0;
}