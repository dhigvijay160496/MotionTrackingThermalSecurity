
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/printk.h>

#define SERVO_NODE DT_NODELABEL(servo0)

/* PWM timing */
#define SERVO_CENTER_US 1500
#define SERVO_LEFT_US   1250
#define SERVO_RIGHT_US  1750

/* Time between position commands */
#define SERVO_DELAY_MS 2000

static const struct pwm_dt_spec servo =
    PWM_DT_SPEC_GET(SERVO_NODE);

/* Set servo position using pulse width */
static int servo_set_position(uint32_t pulse_us)
{
    int ret;

    ret = pwm_set_pulse_dt(
        &servo,
        PWM_USEC(pulse_us)
    );

    if (ret < 0) {
        printk("PWM error: %d\n", ret);
        return ret;
    }

    printk("Servo pulse: %u us\n",
           (unsigned int)pulse_us);

    return 0;
}


int main(void)
{
    int ret;

    printk("\n================================\n");
    printk("MG90S Servo Motor Test\n");
    printk("Board: EFR32MG24\n");
    printk("PWM: TIMER1 Channel 0\n");
    printk("Output: PA5 / EXP Pin 7\n");
    printk("Frequency: 50 Hz\n");
    printk("================================\n");

    if (!pwm_is_ready_dt(&servo)) {
        printk("ERROR: PWM device not ready\n");
        return 0;
    }

    printk("PWM initialized successfully\n");

    /* Start at the center position */
    ret = servo_set_position(SERVO_CENTER_US);

    if (ret < 0) {
        return 0;
    }

    k_msleep(SERVO_DELAY_MS);

    while (1) {

        printk("\nMoving to LEFT position\n");

        ret = servo_set_position(SERVO_LEFT_US);
        if (ret < 0) {
            break;
        }

        k_msleep(SERVO_DELAY_MS);

        printk("\nMoving to CENTER position\n");

        ret = servo_set_position(SERVO_CENTER_US);
        if (ret < 0) {
            break;
        }

        k_msleep(SERVO_DELAY_MS);

        printk("\nMoving to RIGHT position\n");

        ret = servo_set_position(SERVO_RIGHT_US);
        if (ret < 0) {
            break;
        }

        k_msleep(SERVO_DELAY_MS);

        printk("\nReturning to CENTER\n");

        ret = servo_set_position(SERVO_CENTER_US);
        if (ret < 0) {
            break;
        }

        k_msleep(SERVO_DELAY_MS);
    }

    printk("Servo test stopped due to PWM error\n");

    return 0;
}
