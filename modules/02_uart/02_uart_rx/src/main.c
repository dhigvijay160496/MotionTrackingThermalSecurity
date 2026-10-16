
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Get UART peripheral from Devicetree */
#define UART_NODE DT_CHOSEN(zephyr_console)

/* Get UART device structure */
static const struct device *uart_dev =
    DEVICE_DT_GET(UART_NODE);

int main(void)
{
    int ret;
    uint8_t received_char;

    /* Check UART device readiness */
    if (!device_is_ready(uart_dev)) {
        printk("Error: UART device not ready\n");
        return 0;
    }

    printk("\nZephyr UART RX Module Starting...\n");
    printk("UART configured successfully\n");
    printk("Type characters in the serial terminal:\n");

    while (1) {

        /* Check if a character has been received */
        ret = uart_poll_in(uart_dev, &received_char);

        if (ret == 0) {

            /* A character was received successfully */
            if (received_char >= 32 && received_char <= 126) {
                printk("Received: %c | ASCII: %u\n",
                       received_char,
                       (unsigned int)received_char);
            } else {
                printk("Received control byte: %u\n",
                       (unsigned int)received_char);
            }

        } else if (ret != -1) {

            /* Report unexpected UART read errors */
            printk("UART RX error: %d\n", ret);
            break;
        }

        /* Wait 10 milliseconds */
        k_msleep(10);
    }

    return 0;
}
