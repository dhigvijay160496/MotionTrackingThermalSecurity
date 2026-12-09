#pragma once
#include <zephyr/device.h>
void uart_poll_out(const struct device*d,unsigned char c);
int uart_poll_in(const struct device*d,unsigned char *c);
