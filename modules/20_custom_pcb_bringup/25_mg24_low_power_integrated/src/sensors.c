
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/vl53l0x.h>
#include <stdint.h>
#include "sensors.h"

/* I2C peripheral */

static const struct device *i2c_dev =
    DEVICE_DT_GET(DT_NODELABEL(i2c0));

/* Distance sensor */

static const struct device *vl53_dev =
    DEVICE_DT_GET(DT_NODELABEL(vl53l0x));

/* AMG8833 registers */

#define AMG_ADDRESS     0x68
#define AMG_TTHL        0x0E
#define AMG_PIXEL_BASE  0x80

#define PIXEL_COUNT     64
#define PIXEL_BYTES     128

/* Sensor readiness variables */

volatile uint32_t i2c_ready = 0;
volatile uint32_t vl53_ready = 0;

/* AMG8833 debugger variables */

volatile int32_t thermistor_error = -999;
volatile int32_t pixel_error = -999;

volatile uint32_t thermistor_raw = 0;
volatile int32_t thermistor_x16 = 0;

volatile int32_t pixel_x4[PIXEL_COUNT] = {0};

volatile int32_t min_temp_x4 = 0;
volatile int32_t max_temp_x4 = 0;

volatile uint32_t max_pixel_index = 0;
volatile uint32_t max_pixel_row = 0;
volatile uint32_t max_pixel_col = 0;

volatile uint32_t frame_valid = 0;
volatile uint32_t frame_count = 0;

/* VL53L0X debugger variables */

volatile int32_t fetch_error = -999;
volatile int32_t channel_error = -999;
volatile int32_t status_error = -999;

volatile int32_t distance_mm = -1;
volatile int32_t range_status = -1;

volatile uint32_t measurement_valid = 0;
volatile uint32_t measurement_count = 0;
volatile uint32_t valid_count = 0;

/* Combined acquisition status */

volatile uint32_t acquisition_busy = 0;
volatile uint32_t combined_valid = 0;
volatile uint32_t combined_count = 0;


/* =========================================
 * Decode thermistor temperature
 * ========================================= */

static int32_t decode_thermistor(uint16_t raw)
{
    int32_t temperature;

    temperature = raw & 0x07FF;

    if ((raw & 0x0800) != 0)
    {
        temperature = -temperature;
    }

    return temperature;
}


/* =========================================
 * Decode thermal pixel temperature
 * ========================================= */

static int32_t decode_pixel(uint16_t raw)
{
    int32_t temperature;

    temperature = raw & 0x0FFF;

    if ((temperature & 0x0800) != 0)
    {
        temperature = temperature - 4096;
    }

    return temperature;
}


/* =========================================
 * Read AMG8833 thermistor
 * ========================================= */

static void read_thermistor(void)
{
    uint8_t data[2];
    uint16_t raw_value;

    thermistor_error = i2c_burst_read(
        i2c_dev,
        AMG_ADDRESS,
        AMG_TTHL,
        data,
        2);

    if (thermistor_error == 0)
    {
        raw_value =
            ((uint16_t)data[1] << 8)
            | data[0];

        thermistor_raw = raw_value & 0x0FFF;

        thermistor_x16 =
            decode_thermistor(raw_value);
    }
}


/* =========================================
 * Read AMG8833 thermal frame
 * ========================================= */

static void read_thermal_frame(void)
{
    uint8_t data[PIXEL_BYTES];

    uint16_t raw_value;

    int32_t temperature;
    int32_t minimum;
    int32_t maximum;

    uint32_t hottest_pixel;
    uint32_t i;

    frame_valid = 0;

    /* Read all 128 pixel bytes */

    pixel_error = i2c_burst_read(
        i2c_dev,
        AMG_ADDRESS,
        AMG_PIXEL_BASE,
        data,
        PIXEL_BYTES);

    if (pixel_error != 0)
    {
        return;
    }

    minimum = INT32_MAX;
    maximum = INT32_MIN;

    hottest_pixel = 0;

    /* Process all 64 pixels */

    for (i = 0; i < PIXEL_COUNT; i++)
    {
        raw_value =
            ((uint16_t)data[2 * i + 1] << 8)
            | data[2 * i];

        temperature = decode_pixel(raw_value);

        pixel_x4[i] = temperature;

        /* Find coldest pixel */

        if (temperature < minimum)
        {
            minimum = temperature;
        }

        /* Find hottest pixel */

        if (temperature > maximum)
        {
            maximum = temperature;
            hottest_pixel = i;
        }
    }

    /* Store frame statistics */

    min_temp_x4 = minimum;
    max_temp_x4 = maximum;

    max_pixel_index = hottest_pixel;
    max_pixel_row = hottest_pixel / 8;
    max_pixel_col = hottest_pixel % 8;

    frame_count = frame_count + 1;

    frame_valid = 1;
}


/* =========================================
 * Read VL53L0X distance
 * ========================================= */

static void read_distance(void)
{
    struct sensor_value distance;
    struct sensor_value status;

    measurement_valid = 0;

    distance_mm = -1;
    range_status = -1;

    channel_error = -999;
    status_error = -999;

    /* Request a new measurement */

    fetch_error = sensor_sample_fetch(vl53_dev);

    if (fetch_error == 0)
    {
        /* Retrieve distance */

        channel_error = sensor_channel_get(
            vl53_dev,
            SENSOR_CHAN_DISTANCE,
            &distance);

        if (channel_error == 0)
        {
            distance_mm =
                (distance.val1 * 1000)
                + (distance.val2 / 1000);
        }

        /* Retrieve range status */

        status_error = sensor_channel_get(
            vl53_dev,
            (enum sensor_channel)
            SENSOR_CHAN_VL53L0X_RANGE_STATUS,
            &status);

        if (status_error == 0)
        {
            range_status = status.val1;
        }

        /* Validate distance measurement */

        if ((channel_error == 0) &&
            (status_error == 0) &&
            (range_status == 0))
        {
            measurement_valid = 1;

            valid_count = valid_count + 1;
        }
    }

    measurement_count = measurement_count + 1;
}


/* =========================================
 * Sensor debugger snapshot
 * ========================================= */

/* All words are 32 bits; signed temperatures/errors use two's complement. */
enum sensor_debug_index {
    SENSOR_BUSY,
    ACQUISITION_COUNT,
    I2C_READY,
    VL53_READY,
    COMBINED_VALID,
    COMBINED_COUNT,
    FRAME_VALID,
    FRAME_COUNT,
    THERMISTOR_X16,
    MIN_TEMP_X4,
    MAX_TEMP_X4,
    MAX_ROW,
    MAX_COL,
    MEASUREMENT_VALID,
    DISTANCE_MM,
    RANGE_STATUS,
    VALID_COUNT,
    MEASUREMENT_COUNT,
    THERMISTOR_ERROR,
    PIXEL_ERROR,
    FETCH_ERROR,
    CHANNEL_ERROR,
    STATUS_ERROR,
    SENSOR_DEBUG_WORDS
};

volatile uint32_t sensor_debug[SENSOR_DEBUG_WORDS];

#define SENSOR_PERIOD_MS 2000
#define SENSOR_STACK_SIZE 4096
#define SENSOR_PRIORITY 1

K_THREAD_STACK_DEFINE(sensor_stack, SENSOR_STACK_SIZE);
static struct k_thread sensor_thread;

/* The writer publishes a complete frame; the camera thread never waits for I2C. */
K_MUTEX_DEFINE(snapshot_lock);
/* Coalesce notifications; the control thread always reads the latest frame. */
K_SEM_DEFINE(snapshot_ready, 0, 1);

void wait_for_sensor_update(int32_t timeout_ms)
{
    (void)k_sem_take(&snapshot_ready, K_MSEC(timeout_ms));
}
static struct sensor_snapshot latest_snapshot;

bool get_sensor_snapshot(struct sensor_snapshot *out)
{
    if (k_mutex_lock(&snapshot_lock, K_NO_WAIT) != 0) {
        return false;
    }
    *out = latest_snapshot;
    k_mutex_unlock(&snapshot_lock);
    return out->sequence != 0;
}

static void publish_snapshot(void)
{
    k_mutex_lock(&snapshot_lock, K_FOREVER);
    latest_snapshot.thermal_valid = (frame_valid == 1 && pixel_error == 0);
    latest_snapshot.distance_valid = (measurement_valid == 1);
    latest_snapshot.distance_mm = distance_mm;
    latest_snapshot.timestamp_ms = k_uptime_get();
    for (uint32_t i = 0; i < PIXEL_COUNT; i++) {
        latest_snapshot.pixels[i] = pixel_x4[i];
    }
    latest_snapshot.sequence++;
    k_mutex_unlock(&snapshot_lock);
}

static void publish_sensor_debug(void)
{
    sensor_debug[I2C_READY] = i2c_ready;
    sensor_debug[VL53_READY] = vl53_ready;
    sensor_debug[COMBINED_VALID] = combined_valid;
    sensor_debug[COMBINED_COUNT] = combined_count;
    sensor_debug[FRAME_VALID] = frame_valid;
    sensor_debug[FRAME_COUNT] = frame_count;
    sensor_debug[THERMISTOR_X16] = (uint32_t)thermistor_x16;
    sensor_debug[MIN_TEMP_X4] = (uint32_t)min_temp_x4;
    sensor_debug[MAX_TEMP_X4] = (uint32_t)max_temp_x4;
    sensor_debug[MAX_ROW] = max_pixel_row;
    sensor_debug[MAX_COL] = max_pixel_col;
    sensor_debug[MEASUREMENT_VALID] = measurement_valid;
    sensor_debug[DISTANCE_MM] = (uint32_t)distance_mm;
    sensor_debug[RANGE_STATUS] = (uint32_t)range_status;
    sensor_debug[VALID_COUNT] = valid_count;
    sensor_debug[MEASUREMENT_COUNT] = measurement_count;
    sensor_debug[THERMISTOR_ERROR] = (uint32_t)thermistor_error;
    sensor_debug[PIXEL_ERROR] = (uint32_t)pixel_error;
    sensor_debug[FETCH_ERROR] = (uint32_t)fetch_error;
    sensor_debug[CHANNEL_ERROR] = (uint32_t)channel_error;
    sensor_debug[STATUS_ERROR] = (uint32_t)status_error;
}

/* Only this thread accesses the sensor driver and I2C transactions. */
static void sensor_acquisition(void *arg1, void *arg2, void *arg3)
{
    (void)arg1;
    (void)arg2;
    (void)arg3;

    sensor_debug[SENSOR_BUSY] = 1;

    if (device_is_ready(i2c_dev))
    {
        i2c_ready = 1;
    }

    if (device_is_ready(vl53_dev))
    {
        vl53_ready = 1;
    }

    /* The VL53L0X driver owns XSHUT (PC00). */
    publish_sensor_debug();
    sensor_debug[SENSOR_BUSY] = 0;
    k_msleep(500);

    while (1)
    {
        int64_t start = k_uptime_get();
        int64_t elapsed;

        sensor_debug[SENSOR_BUSY] = 1;
        acquisition_busy = 1;
        combined_valid = 0;

        if (i2c_ready == 1)
        {
            read_thermistor();
            read_thermal_frame();
        }

        if (vl53_ready == 1)
        {
            read_distance();
        }

        if ((frame_valid == 1) &&
            (thermistor_error == 0) &&
            (measurement_valid == 1))
        {
            combined_valid = 1;
            combined_count = combined_count + 1;
        }

        publish_snapshot();
        publish_sensor_debug();
        sensor_debug[ACQUISITION_COUNT]++;
        acquisition_busy = 0;
        sensor_debug[SENSOR_BUSY] = 0;
        k_sem_give(&snapshot_ready);

        /* Aim for two seconds between acquisition start times. */
        elapsed = k_uptime_get() - start;
        if (elapsed < SENSOR_PERIOD_MS)
        {
            k_msleep((int32_t)(SENSOR_PERIOD_MS - elapsed));
        }
        else
        {
            k_msleep(1);
        }
    }
}

void start_sensor_acquisition(void)
{
    k_thread_create(&sensor_thread, sensor_stack,
                    K_THREAD_STACK_SIZEOF(sensor_stack),
                    sensor_acquisition, NULL, NULL, NULL,
                    K_PRIO_PREEMPT(SENSOR_PRIORITY), 0, K_NO_WAIT);
}
