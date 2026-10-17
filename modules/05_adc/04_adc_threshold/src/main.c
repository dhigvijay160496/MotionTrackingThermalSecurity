
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/sys/printk.h>

#include <stdint.h>
#include <stdbool.h>

/* ADC configuration */
#define ADC_NODE DT_NODELABEL(adc0)
#define ADC_CHANNEL_ID 0
#define ADC_INPUT_AVDD 0x10
#define ADC_RESOLUTION 12

/* Internal ADC input measures AVDD / 4 */
#define AVDD_DIVIDER 4

/* ADC sampling interval */
#define SAMPLE_INTERVAL_MS 2000

/* Thresholds used for testing */
#define LOW_THRESHOLD_MV 3280
#define HIGH_THRESHOLD_MV 3300

/* Change threshold after four samples */
#define SAMPLES_PER_THRESHOLD 4

static const struct device *adc_dev =
    DEVICE_DT_GET(ADC_NODE);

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

static const struct adc_sequence sequence = {
    .channels = BIT(ADC_CHANNEL_ID),
    .buffer = &adc_sample,
    .buffer_size = sizeof(adc_sample),
    .resolution = ADC_RESOLUTION,
};

/* Timer and semaphore */
K_SEM_DEFINE(adc_sem, 0, 1);

static void adc_timer_handler(struct k_timer *timer)
{
    k_sem_give(&adc_sem);
}

K_TIMER_DEFINE(adc_timer, adc_timer_handler, NULL);

int main(void)
{
    int ret;
    uint16_t reference_mv;
    int32_t input_mv;
    int32_t avdd_mv;
    int32_t threshold_mv;

    uint32_t sample_count = 0;

    bool voltage_high;
    bool previous_high = false;
    bool first_sample = true;

    printk("\nZephyr ADC Threshold Detection\n");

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

    reference_mv = adc_ref_internal(adc_dev);

    if (reference_mv == 0U) {
        printk("ADC reference unavailable\n");
        return 0;
    }

    printk("ADC initialized successfully\n");
    printk("Sampling interval: 2000 ms\n");
    printk("Threshold test: 3280 / 3300 mV\n");

    /* Start periodic ADC timer */
    k_timer_start(&adc_timer,
                  K_MSEC(SAMPLE_INTERVAL_MS),
                  K_MSEC(SAMPLE_INTERVAL_MS));

    while (1) {

        /* Wait for timer event */
        k_sem_take(&adc_sem, K_FOREVER);

        /* Read ADC */
        ret = adc_read(adc_dev, &sequence);

        if (ret < 0) {
            printk("ADC read failed: %d\n", ret);
            continue;
        }

        /* Convert raw reading to millivolts */
        input_mv = (int32_t)adc_sample;

        ret = adc_raw_to_millivolts(
            reference_mv,
            channel_cfg.gain,
            ADC_RESOLUTION,
            &input_mv
        );

        if (ret < 0) {
            printk("Conversion error: %d\n", ret);
            continue;
        }

        avdd_mv = input_mv * AVDD_DIVIDER;

        /*
         * Alternate the threshold every four samples.
         * This tests both HIGH and LOW conditions.
         */
        if (((sample_count / SAMPLES_PER_THRESHOLD) % 2U) == 0U) {
            threshold_mv = LOW_THRESHOLD_MV;
        } else {
            threshold_mv = HIGH_THRESHOLD_MV;
        }

        sample_count++;

        /* Compare measured voltage against threshold */
        voltage_high = (avdd_mv >= threshold_mv);

        printk("-----------------------------\n");
        printk("Sample: %u\n", sample_count);
        printk("AVDD: %ld mV\n", (long)avdd_mv);
        printk("Threshold: %ld mV\n", (long)threshold_mv);

        if (voltage_high) {
            printk("Voltage Status: HIGH\n");
        } else {
            printk("Voltage Status: LOW\n");
        }

        /* Detect first result or state transition */
        if (first_sample || voltage_high != previous_high) {

            if (voltage_high) {
                printk("EVENT: Voltage above threshold\n");
            } else {
                printk("EVENT: Voltage below threshold\n");
            }
        }

        previous_high = voltage_high;
        first_sample = false;
    }

    return 0;
}
