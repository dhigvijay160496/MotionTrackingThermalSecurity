#ifndef MTS_SENSORS_H
#define MTS_SENSORS_H

#include <stdint.h>
#include <stdbool.h>

struct sensor_snapshot {
    uint32_t sequence;
    bool thermal_valid;
    bool distance_valid;
    int32_t distance_mm;
    int64_t timestamp_ms;
    int32_t pixels[64];
};

void start_sensor_acquisition(void);
void wait_for_sensor_update(int32_t timeout_ms);
bool get_sensor_snapshot(struct sensor_snapshot *out);

#endif
