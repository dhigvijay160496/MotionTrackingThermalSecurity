
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

#define UART_NODE DT_CHOSEN(zephyr_console)

#define RX_POLL_DELAY_MS 10

static const struct device *uart_dev =
    DEVICE_DT_GET(UART_NODE);

/* Send a complete string, one character at a time */
static void uart_send_text(const struct device *dev,
                           const char *message)
{
    int index = 0;

    while (message[index] != '\0') {
        uart_poll_out(dev, message[index]);
        index++;
    }
}

int main(void)
{
    unsigned char received_byte;
    uint32_t rx_count = 0;
    int ret;

    if (!device_is_ready(uart_dev)) {
        printk("ERROR: UART device not ready\n");
        return 0;
    }

    uart_send_text(uart_dev,
        "\r\n================================\r\n");

    uart_send_text(uart_dev,
        "ESP32-S3 UART Polling and Echo\r\n");

    uart_send_text(uart_dev,
        "================================\r\n");

    uart_send_text(uart_dev,
        "UART TX: Successful\r\n");

    uart_send_text(uart_dev,
        "Type characters in COM9 terminal.\r\n");

    while (1) {

        ret = uart_poll_in(uart_dev, &received_byte);

        if (ret == 0) {

            rx_count++;

            if (received_byte == '\r' ||
                received_byte == '\n') {

                uart_send_text(uart_dev, "\r\n");

            } else {

                /* Echo received character */
                uart_poll_out(uart_dev, received_byte);

                printk("  [RX count=%u, ASCII=%u, HEX=0x%02X]\r\n",
                       (unsigned int)rx_count,
                       (unsigned int)received_byte,
                       (unsigned int)received_byte);
            }

        } else if (ret == -1) {

            /* No character available */
            k_msleep(RX_POLL_DELAY_MS);

        } else {

            printk("UART receive error: %d\n", ret);
            break;
        }
    }

    return 0;
}
