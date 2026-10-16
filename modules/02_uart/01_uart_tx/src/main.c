
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>

/* Get UART device from Devicetree */
#define UART_NODE DT_CHOSEN(zephyr_console)

static const struct device *uart_dev =
    DEVICE_DT_GET(UART_NODE);

/* Function to transmit a string through UART */
static void uart_send_string(const char *message)
{
    int i = 0;

    /* Send each character individually */
    while (message[i] != '\0') {

        uart_poll_out(uart_dev, message[i]);

        i++;
    }
}

int main(void)
{
    int count = 0;

    /* Check if UART device is ready */
    if (!device_is_ready(uart_dev)) {
        return 0;
    }

    uart_send_string("\r\n");
    uart_send_string("Zephyr UART TX Module Starting...\r\n");

    while (1) {

        uart_send_string("Hello from EFR32xG24 UART!\r\n");

        count++;

        if (count >= 10) {
            uart_send_string("10 messages transmitted!\r\n");
            count = 0;
        }

        /* Wait one second */
        k_msleep(1000);
    }

    return 0;
}
