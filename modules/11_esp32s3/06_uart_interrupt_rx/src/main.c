
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>

#include <stdint.h>
#include <stdio.h>

#define UART_NODE DT_CHOSEN(zephyr_console)

#define RX_QUEUE_LENGTH 32

static const struct device *uart_dev =
    DEVICE_DT_GET(UART_NODE);

/* Queue stores up to 32 received bytes */
K_MSGQ_DEFINE(rx_queue,
              sizeof(uint8_t),
              RX_QUEUE_LENGTH,
              1);

/* Send a string over UART */
static void uart_send_text(const char *message)
{
    int index = 0;

    while (message[index] != '\0') {

        uart_poll_out(uart_dev,
                      (unsigned char)message[index]);

        index++;
    }
}

/* UART interrupt callback */
static void uart_rx_callback(const struct device *dev,
                             void *user_data)
{
    uint8_t received_byte;
    int ret;

    (void)user_data;

    uart_irq_update(dev);

    if (uart_irq_rx_ready(dev)) {

        while (uart_fifo_read(dev,
                              &received_byte,
                              1) == 1) {

            /* Copy received byte into message queue */
            ret = k_msgq_put(&rx_queue,
                             &received_byte,
                             K_NO_WAIT);

            /* In this basic test, a full queue drops the byte */
            (void)ret;
        }
    }
}

int main(void)
{
    int ret;
    uint8_t received_byte;
    uint32_t rx_count = 0;
    char message[100];

    if (!device_is_ready(uart_dev)) {
        return 0;
    }

    uart_send_text(
        "\r\nESP32-S3 Interrupt-Driven UART Test\r\n"
    );

    /* Register interrupt callback */
    ret = uart_irq_callback_user_data_set(
        uart_dev,
        uart_rx_callback,
        NULL
    );

    if (ret < 0) {

        uart_send_text(
            "ERROR: UART interrupt callback failed\r\n"
        );

        return 0;
    }

    /* Enable receive interrupts */
    uart_irq_rx_enable(uart_dev);

    uart_send_text(
        "UART RX interrupt enabled\r\n"
    );

    uart_send_text(
        "Type characters in COM9 terminal\r\n"
    );

    while (1) {

        /* Wait until ISR places a byte in queue */
        ret = k_msgq_get(
            &rx_queue,
            &received_byte,
            K_FOREVER
        );

        if (ret == 0) {

            rx_count++;

            if (received_byte == '\r' ||
                received_byte == '\n') {

                uart_send_text("\r\n");

            } else {

                /* Echo the received character */
                uart_poll_out(uart_dev, received_byte);

                snprintf(
                    message,
                    sizeof(message),
                    "  [THREAD RX=%u ASCII=%u HEX=0x%02X]\r\n",
                    (unsigned int)rx_count,
                    (unsigned int)received_byte,
                    (unsigned int)received_byte
                );

                uart_send_text(message);
            }
        }
    }

    return 0;
}
