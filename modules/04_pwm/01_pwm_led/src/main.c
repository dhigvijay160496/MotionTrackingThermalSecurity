
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Get PWM LED0 from Devicetree */
#define PWM_LED0_NODE DT_ALIAS(pwm_led0)

/* Set PWM period to 1 ms = 1000 Hz */
#define PWM_PERIOD_NS PWM_MSEC(1)

/* Retrieve PWM controller, channel and flags */
static const struct pwm_dt_spec pwm_led =
    PWM_DT_SPEC_GET(PWM_LED0_NODE);

/* Set LED brightness from 0 to 100 percent */
static int set_led_brightness(uint32_t duty_percent)
{
    uint32_t pulse_width;

    if (duty_percent > 100) {
        return -1;
    }

    /* Calculate ON time */
    pulse_width = (PWM_PERIOD_NS / 100U) * duty_percent;

    /* Configure PWM output */
    return pwm_set_dt(&pwm_led,
                      PWM_PERIOD_NS,
                      pulse_width);
}

int main(void)
{
    int ret;

    uint32_t brightness_levels[] = {
        0, 25, 50, 75, 100
    };

    printk("\nZephyr PWM LED Module Starting...\n");

    /* Verify PWM controller */
    if (!pwm_is_ready_dt(&pwm_led)) {
        printk("Error: PWM device not ready\n");
        return 0;
    }

    printk("PWM device ready\n");
    printk("PWM frequency: 1000 Hz\n");

    while (1) {

        for (int i = 0; i < 5; i++) {

            uint32_t duty = brightness_levels[i];

            ret = set_led_brightness(duty);

            if (ret < 0) {
                printk("PWM configuration error: %d\n", ret);
                return 0;
            }

            printk("LED Brightness: %u%%\n", duty);

            k_msleep(1000);
        }
    }

    return 0;
}
