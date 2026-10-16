
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>

#include <stdint.h>

/* Get USART0 from board Devicetree */
#define UART_NODE DT_CHOSEN(zephyr_console)

/* Get the UART device */
static const struct device *uart_dev =
    DEVICE_DT_GET(UART_NODE);

/*
 * Message queue for received characters.
 *
 * Each message stores 1 byte.
 * The queue can hold up to 128 characters.
 */
K_MSGQ_DEFINE(rx_queue, sizeof(uint8_t), 128, 1);

/* Function to transmit a string */
static void uart_send_string(const char *message)
{
    int index = 0;

    while (message[index] != '\0') {

        uart_poll_out(uart_dev, message[index]);

        index++;
    }
}

/*
 * UART interrupt callback.
 *
 * Called by Zephyr when the UART generates
 * an enabled interrupt.
 */
static void uart_interrupt_callback(
    const struct device *dev,
    void *user_data)
{
    uint8_t received_char;

    ARG_UNUSED(user_data);

    /* Update UART interrupt status */
    uart_irq_update(dev);

    /* Check whether received data is available */
    if (uart_irq_rx_ready(dev)) {

        /* Read characters until RX FIFO is empty */
        while (uart_fifo_read(dev, &received_char, 1) == 1) {

            /*
             * Place received character into queue.
             *
             * K_NO_WAIT is required because the ISR
             * must not block.
             */
            (void)k_msgq_put(&rx_queue,
                             &received_char,
                             K_NO_WAIT);
        }
    }
}

int main(void)
{
    int ret;
    uint8_t received_char;

    /* Check UART device readiness */
    if (!device_is_ready(uart_dev)) {
        return 0;
    }

    uart_send_string("\r\n");
    uart_send_string("Zephyr UART Interrupt Module\r\n");

    /* Register UART interrupt callback */
    ret = uart_irq_callback_user_data_set(
        uart_dev,
        uart_interrupt_callback,
        NULL
    );

    if (ret < 0) {
        uart_send_string("Error: UART interrupt callback failed\r\n");
        return 0;
    }

    /* Enable UART receive interrupts */
    uart_irq_rx_enable(uart_dev);

    uart_send_string("UART RX interrupts enabled\r\n");
    uart_send_string("Type characters to test:\r\n");

    while (1) {

        /*
         * Wait for a received character.
         *
         * The main thread sleeps while
         * the message queue is empty.
         */
        ret = k_msgq_get(
            &rx_queue,
            &received_char,
            K_FOREVER
        );

        if (ret == 0) {

            /* Echo received character */
            if (received_char == '\r' ||
                received_char == '\n') {

                uart_send_string("\r\n");

            } else {

                uart_poll_out(uart_dev, received_char);
            }
        }
    }

    return 0;
}
