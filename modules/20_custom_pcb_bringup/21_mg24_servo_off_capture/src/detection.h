#ifndef MTS_DETECTION_H
#define MTS_DETECTION_H
#include <stdint.h>
#include <stdbool.h>
#define CALIBRATION_FRAMES 10
#define WARM_DELTA_X4 8
#define PEAK_DELTA_X4 12
#define MIN_WARM_PIXELS 4
#define DETECT_FRAMES 2
#define CLEAR_FRAMES 3

struct thermal_metrics {
    uint32_t warm_count;
    int32_t peak_x4;
    int32_t row_x100;
    int32_t col_x100;
    bool candidate;
    bool clear;
};
void thermal_metrics_calculate(const int32_t *pixels, const int32_t *background,
                               struct thermal_metrics *result);
#endif
