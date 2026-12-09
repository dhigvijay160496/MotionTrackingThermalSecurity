#include <zephyr/device.h>
#define GPIO_OUTPUT_INACTIVE 0
#define GPIO_INPUT 1
int gpio_pin_set(const struct device *d, int pin, int value);
int gpio_pin_get(const struct device *d, int pin);
int gpio_pin_configure(const struct device *d, int pin, int flags);
