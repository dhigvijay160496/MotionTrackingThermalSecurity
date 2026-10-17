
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

/* Internal AVDD divider */
#define AVDD_DIVIDER 4

/* Sampling interval */
#define SAMPLE_INTERVAL_MS 2000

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

/* ADC sample buffer */
static uint16_t adc_sample;

/* ADC sequence */
static const struct adc_sequence sequence = {
    .channels = BIT(ADC_CHANNEL_ID),
    .buffer = &adc_sample,
    .buffer_size = sizeof(adc_sample),
    .resolution = ADC_RESOLUTION,
};

/* Semaphore for ADC sampling */
K_SEM_DEFINE(adc_sem, 0, 1);

/* Timer callback */
static void adc_timer_handler(struct k_timer *timer)
{
    /* Wake the application thread */
    k_sem_give(&adc_sem);
}

/* Define Zephyr kernel timer */
K_TIMER_DEFINE(adc_timer, adc_timer_handler, NULL);

int main(void)
{
    int ret;
    uint16_t reference_mv;
    int32_t input_mv;
    int32_t avdd_mv;
    uint32_t sample_count = 0;

    printk("\nZephyr Periodic ADC Sampling\n");

    /* Check ADC device */
    if (!device_is_ready(adc_dev)) {
        printk("Error: ADC device not ready\n");
        return 0;
    }

    /* Configure ADC channel */
    ret = adc_channel_setup(adc_dev, &channel_cfg);

    if (ret < 0) {
        printk("ADC setup failed: %d\n", ret);
        return 0;
    }

    /* Get ADC reference */
    reference_mv = adc_ref_internal(adc_dev);

    if (reference_mv == 0) {
        printk("ADC reference unavailable\n");
        return 0;
    }

    printk("ADC initialized successfully\n");
    printk("Sampling interval: 2000 ms\n");

    /* Start periodic timer */
    k_timer_start(&adc_timer,
                  K_MSEC(SAMPLE_INTERVAL_MS),
                  K_MSEC(SAMPLE_INTERVAL_MS));

    while (1) {

        /* Wait until timer signals sampling */
        k_sem_take(&adc_sem, K_FOREVER);

        /* Read ADC */
        ret = adc_read(adc_dev, &sequence);

        if (ret < 0) {
            printk("ADC read failed: %d\n", ret);
            continue;
        }

        /* Convert to voltage */
        input_mv = (int32_t)adc_sample;

        ret = adc_raw_to_millivolts(
            reference_mv,
            channel_cfg.gain,
            ADC_RESOLUTION,
            &input_mv
        );

        if (ret < 0) {
            printk("Voltage conversion failed: %d\n", ret);
            continue;
        }

        avdd_mv = input_mv * AVDD_DIVIDER;

        sample_count++;

        printk("-----------------------------\n");
        printk("Sample Number: %u\n", sample_count);
        printk("System Uptime: %lld ms\n",
               (long long)k_uptime_get());
        printk("ADC Raw Value: %u\n", adc_sample);
        printk("Estimated AVDD: %ld mV\n",
               (long)avdd_mv);
    }

    return 0;
}
