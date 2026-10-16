
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Get USART0 through the console Devicetree entry */
#define UART_NODE DT_CHOSEN(zephyr_console)

/* Zephyr UART device */
static const struct device *uart_dev =
    DEVICE_DT_GET(UART_NODE);

/* Transmit one character */
static void uart_send_char(uint8_t character)
{
    uart_poll_out(uart_dev, character);
}

/* Transmit a string */
static void uart_send_string(const char *message)
{
    int index = 0;

    while (message[index] != '\0') {
        uart_send_char(message[index]);
        index++;
    }
}

int main(void)
{
    int ret;
    uint8_t received_char;

    /* Check whether USART0 is ready */
    if (!device_is_ready(uart_dev)) {
        return 0;
    }

    uart_send_string("\r\n");
    uart_send_string("Zephyr UART Echo Module Starting...\r\n");
    uart_send_string("Type characters to test UART echo:\r\n");

    while (1) {

        /* Check for an incoming character */
        ret = uart_poll_in(uart_dev, &received_char);

        if (ret == 0) {

            /* Handle Enter key */
            if (received_char == '\r') {
                uart_send_string("\r\n");
            }

            /* Handle newline */
            else if (received_char == '\n') {
                uart_send_string("\r\n");
            }

            /* Echo the received character */
            else {
                uart_send_char(received_char);
            }

        } else if (ret != -1) {

            printk("UART receive error: %d\n", ret);
            break;
        }

        /* Allow other Zephyr threads to execute */
        k_msleep(1);
    }

    return 0;
}
