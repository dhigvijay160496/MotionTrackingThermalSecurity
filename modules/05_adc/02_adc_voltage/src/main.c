
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>

/* ADC configuration */
#define ADC_NODE DT_NODELABEL(adc0)
#define ADC_CHANNEL_ID 0
#define ADC_INPUT_AVDD 0x10
#define ADC_RESOLUTION 12

/* Internal input represents AVDD divided by four */
#define AVDD_DIVIDER 4

static const struct device *adc_dev =
    DEVICE_DT_GET(ADC_NODE);

/* ADC channel configuration */
static const struct adc_channel_cfg channel_cfg = {
    .gain = ADC_GAIN_1,
    .reference = ADC_REF_INTERNAL,
    .acquisition_time = ADC_ACQ_TIME_DEFAULT,
    .channel_id = ADC_CHANNEL_ID,
    .differential = 0,
    .input_positive = ADC_INPUT_AVDD,
};

/* ADC data buffer */
static uint16_t adc_sample;

/* ADC sampling sequence */
static const struct adc_sequence sequence = {
    .channels = BIT(ADC_CHANNEL_ID),
    .buffer = &adc_sample,
    .buffer_size = sizeof(adc_sample),
    .resolution = ADC_RESOLUTION,
};

int main(void)
{
    int ret;
    uint16_t reference_mv;
    int32_t input_mv;
    int32_t avdd_mv;

    printk("\nZephyr ADC Voltage Conversion\n");

    /* Verify ADC device */
    if (!device_is_ready(adc_dev)) {
        printk("Error: ADC device not ready\n");
        return 0;
    }

    /* Configure channel */
    ret = adc_channel_setup(adc_dev, &channel_cfg);

    if (ret < 0) {
        printk("ADC setup failed: %d\n", ret);
        return 0;
    }

    /* Get internal ADC reference voltage */
    reference_mv = adc_ref_internal(adc_dev);

    if (reference_mv == 0U) {
        printk("Error: Internal reference unavailable\n");
        return 0;
    }

    printk("ADC Reference: %u mV\n", reference_mv);
    printk("ADC Resolution: 12 bits\n");
    printk("Input: Internal AVDD / 4\n");

    while (1) {

        /* Read raw ADC value */
        ret = adc_read(adc_dev, &sequence);

        if (ret < 0) {
            printk("ADC read failed: %d\n", ret);
            k_msleep(1000);
            continue;
        }

        /* Convert raw ADC counts to millivolts */
        input_mv = (int32_t)adc_sample;

        ret = adc_raw_to_millivolts(
            reference_mv,
            channel_cfg.gain,
            ADC_RESOLUTION,
            &input_mv
        );

        if (ret < 0) {
            printk("Voltage conversion failed: %d\n", ret);
            k_msleep(1000);
            continue;
        }

        /* Convert AVDD/4 to actual AVDD */
        avdd_mv = input_mv * AVDD_DIVIDER;

        printk("-----------------------------\n");
        printk("ADC Raw Value: %u\n", adc_sample);
        printk("ADC Input Voltage: %ld mV\n",
               (long)input_mv);
        printk("Estimated AVDD: %ld mV\n",
               (long)avdd_mv);

        k_msleep(1000);
    }

    return 0;
}
