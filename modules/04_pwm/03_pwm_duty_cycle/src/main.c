
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* PWM LED from Devicetree */
#define PWM_LED_NODE DT_ALIAS(pwm_led0)

/* Fixed frequency: 2 Hz = 500 ms period */
#define PWM_PERIOD_NS PWM_MSEC(500)

/* Each duty-cycle test runs for 5 seconds */
#define TEST_DURATION_MS 5000

/* Get PWM device information */
static const struct pwm_dt_spec pwm_led =
    PWM_DT_SPEC_GET(PWM_LED_NODE);

/* Duty cycles to test */
static const uint32_t duty_cycles[] = {
    10, 25, 50, 75, 90
};

/* Configure PWM duty cycle */
static int configure_duty_cycle(uint32_t duty_percent)
{
    uint32_t pulse_width_ns;

    /* Validate duty cycle */
    if (duty_percent > 100) {
        return -1;
    }

    /* Calculate active pulse duration */
    pulse_width_ns =
        (PWM_PERIOD_NS / 100U) * duty_percent;

    /* Apply PWM configuration */
    return pwm_set_dt(&pwm_led,
                      PWM_PERIOD_NS,
                      pulse_width_ns);
}

int main(void)
{
    int ret;
    uint32_t duty;
    uint32_t on_time_ms;
    uint32_t off_time_ms;

    printk("\nZephyr PWM Duty Cycle Module Starting...\n");

    /* Verify PWM controller */
    if (!pwm_is_ready_dt(&pwm_led)) {
        printk("Error: PWM controller not ready\n");
        return 0;
    }

    printk("PWM frequency: 2 Hz\n");
    printk("PWM period: 500 ms\n");

    while (1) {

        for (int i = 0; i < ARRAY_SIZE(duty_cycles); i++) {

            duty = duty_cycles[i];

            /* Set duty cycle */
            ret = configure_duty_cycle(duty);

            if (ret < 0) {
                printk("PWM configuration failed: %d\n", ret);
                return 0;
            }

            /* Calculate ON and OFF time */
            on_time_ms = (500U * duty) / 100U;
            off_time_ms = 500U - on_time_ms;

            printk("-----------------------------\n");
            printk("Duty Cycle: %u%%\n", duty);
            printk("ON Time: %u ms\n", on_time_ms);
            printk("OFF Time: %u ms\n", off_time_ms);

            /* Hold current duty cycle for 5 seconds */
            k_msleep(TEST_DURATION_MS);
        }
    }

    return 0;
}
