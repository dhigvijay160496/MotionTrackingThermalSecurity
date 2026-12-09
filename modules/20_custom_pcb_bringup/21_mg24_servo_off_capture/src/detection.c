#include "detection.h"

/* Integer arithmetic: temperatures in quarter degrees, coordinates x100. */
void thermal_metrics_calculate(const int32_t *pixels, const int32_t *background,
                               struct thermal_metrics *result)
{
    int32_t weight_sum = 0;
    int32_t row_sum = 0;
    int32_t col_sum = 0;
    result->warm_count = 0;
    result->peak_x4 = 0;
    result->row_x100 = -1;
    result->col_x100 = -1;
    for (int32_t i = 0; i < 64; i++) {
        int32_t delta = pixels[i] - background[i];
        if (delta > result->peak_x4) {
            result->peak_x4 = delta;
        }
        if (delta >= WARM_DELTA_X4) {
            result->warm_count++;
            weight_sum += delta;
            row_sum += (i / 8) * delta;
            col_sum += (i % 8) * delta;
        }
    }
    if (weight_sum > 0) {
        result->row_x100 = (row_sum * 100 + weight_sum / 2) / weight_sum;
        result->col_x100 = (col_sum * 100 + weight_sum / 2) / weight_sum;
    }
    result->candidate = (result->warm_count >= MIN_WARM_PIXELS &&
                         result->peak_x4 >= PEAK_DELTA_X4);
    /* Conservative rearm: both conditions must return below threshold. */
    result->clear = (result->warm_count < MIN_WARM_PIXELS &&
                     result->peak_x4 < PEAK_DELTA_X4);
}
