
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>

#include <errno.h>
#include <stdio.h>

#include "camera_xclk.h"

/*
 * OV5640 external clock:
 *
 * Target frequency: 20 MHz
 * Period: 50 ns
 * High time: 25 ns
 * Duty cycle: 50%
 *
 * This is generated using LEDC hardware,
 * not by toggling a GPIO in software.
 */

#define CAMERA_XCLK_CHANNEL 0

#define CAMERA_XCLK_PERIOD_NS 50
#define CAMERA_XCLK_PULSE_NS  25

static const struct device *const xclk_device =
    DEVICE_DT_GET(DT_NODELABEL(ledc0));

int camera_xclk_start(camera_xclk_output_t output)
{
    int result;
    char message[100];

    output("\n[XCLK] Initializing camera clock...\n");

    /*
     * Make sure the PWM peripheral
     * was initialized successfully.
     */
    if (!device_is_ready(xclk_device)) {

        output("[XCLK] LEDC device not ready.\n");

        return -ENODEV;
    }

    /*
     * Configure LEDC channel 0.
     *
     * Hardware PWM will continue to run
     * while other Zephyr threads execute.
     */
    result = pwm_set(
        xclk_device,
        CAMERA_XCLK_CHANNEL,
        PWM_NSEC(CAMERA_XCLK_PERIOD_NS),
        PWM_NSEC(CAMERA_XCLK_PULSE_NS),
        PWM_POLARITY_NORMAL
    );

    if (result != 0) {

        snprintf(
            message,
            sizeof(message),
            "[XCLK] PWM configuration failed: %d\n",
            result
        );

        output(message);

        return result;
    }

    output(
        "[XCLK] PWM configured for 20 MHz, "
        "50% duty cycle on GPIO6.\n"
    );

    /*
     * Give the sensor time to receive
     * the clock before I2C communication.
     */
    k_msleep(20);

    return 0;
}
