
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* Select IADC0 */
#define ADC_NODE DT_NODELABEL(adc0)

/* ADC channel used for this experiment */
#define ADC_CHANNEL_ID 0

/* Internal AVDD / 4 input */
#define ADC_INPUT_AVDD 0x10

/* ADC resolution */
#define ADC_RESOLUTION 12

/* Get ADC device */
static const struct device *adc_dev =
    DEVICE_DT_GET(ADC_NODE);

/* Configure ADC channel */
static const struct adc_channel_cfg channel_cfg = {
    .gain = ADC_GAIN_1,
    .reference = ADC_REF_INTERNAL,
    .acquisition_time = ADC_ACQ_TIME_DEFAULT,
    .channel_id = ADC_CHANNEL_ID,
    .differential = 0,
    .input_positive = ADC_INPUT_AVDD,
};

/* ADC sample storage */
static uint16_t adc_sample;

/* Configure ADC read operation */
static const struct adc_sequence sequence = {
    .channels = BIT(ADC_CHANNEL_ID),
    .buffer = &adc_sample,
    .buffer_size = sizeof(adc_sample),
    .resolution = ADC_RESOLUTION,
};

int main(void)
{
    int ret;

    printk("\nZephyr IADC Internal AVDD Test\n");

    /* Verify ADC device */
    if (!device_is_ready(adc_dev)) {
        printk("Error: IADC0 not ready\n");
        return 0;
    }

    printk("IADC0 initialized successfully\n");

    /* Configure ADC channel */
    ret = adc_channel_setup(adc_dev, &channel_cfg);

    if (ret < 0) {
        printk("ADC channel setup failed: %d\n", ret);
        return 0;
    }

    printk("ADC channel configured successfully\n");
    printk("Input: Internal AVDD / 4\n");
    printk("Resolution: 12 bits\n");

    while (1) {

        /* Perform ADC conversion */
        ret = adc_read(adc_dev, &sequence);

        if (ret < 0) {
            printk("ADC read failed: %d\n", ret);
        } else {
            printk("ADC Raw Value: %u\n", adc_sample);
        }

        /* Read once per second */
        k_msleep(1000);
    }

    return 0;
}
