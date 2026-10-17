
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Get onboard PWM LED0 */
#define PWM_LED_NODE DT_ALIAS(pwm_led0)

/* Fixed duty cycle */
#define DUTY_CYCLE_PERCENT 50U

/* Duration of each frequency test */
#define TEST_DURATION_MS 5000

/* PWM device from Devicetree */
static const struct pwm_dt_spec pwm_led =
    PWM_DT_SPEC_GET(PWM_LED_NODE);

/* Frequency test configuration */
struct pwm_test {
    uint32_t frequency_hz;
    uint32_t period_ns;
};

/* Frequency and period values */
static const struct pwm_test tests[] = {
    {2,    PWM_MSEC(500)},
    {10,   PWM_MSEC(100)},
    {100,  PWM_MSEC(10)},
    {1000, PWM_MSEC(1)}
};

/* Function to configure PWM */
static int configure_pwm(uint32_t period_ns)
{
    uint32_t pulse_width_ns;

    /* Calculate 50% duty cycle */
    pulse_width_ns =
        (period_ns / 100U) * DUTY_CYCLE_PERCENT;

    /* Apply PWM settings */
    return pwm_set_dt(&pwm_led,
                      period_ns,
                      pulse_width_ns);
}

int main(void)
{
    int ret;

    printk("\nZephyr PWM Frequency Module Starting...\n");

    /* Check PWM controller */
    if (!pwm_is_ready_dt(&pwm_led)) {
        printk("Error: PWM controller not ready\n");
        return 0;
    }

    printk("PWM controller ready\n");
    printk("Duty cycle fixed at 50%%\n");

    while (1) {

        /* Execute each frequency test */
        for (int i = 0;
             i < (int)ARRAY_SIZE(tests);
             i++) {

            ret = configure_pwm(tests[i].period_ns);

            if (ret < 0) {
                printk("PWM error at %u Hz: %d\n",
                       tests[i].frequency_hz,
                       ret);
                return 0;
            }

            printk("-----------------------------\n");
            printk("PWM Frequency: %u Hz\n",
                   tests[i].frequency_hz);

            printk("PWM Period: %u ns\n",
                   tests[i].period_ns);

            printk("Duty Cycle: 50%%\n");

            /* Run frequency for 5 seconds */
            k_msleep(TEST_DURATION_MS);
        }
    }

    return 0;
}
