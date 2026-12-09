#include "aim.h"

uint32_t aim_clamp_us(uint32_t requested_us)
{
    if (requested_us < AIM_MIN_US) { return AIM_MIN_US; }
    if (requested_us > AIM_MAX_US) { return AIM_MAX_US; }
    return requested_us;
}

bool aim_config_valid(uint32_t center_col_x100, uint32_t col_increases_right)
{
    return center_col_x100 >= AIM_MIN_CENTER_COL_X100 &&
           center_col_x100 <= AIM_MAX_CENTER_COL_X100 &&
           col_increases_right <= 1U;
}

/* The PCB is now rotated 90 degrees from the old calibration.
 * Column, not row, is the horizontal coordinate. Negative = left. */
int32_t aim_horizontal_from_col(int32_t col_x100, uint32_t center_col_x100,
                               uint32_t col_increases_right)
{
    int32_t horizontal;
    if (!aim_config_valid(center_col_x100, col_increases_right) ||
        col_x100 < 0 || col_x100 > AIM_LAST_COL_X100) {
        return 0;
    }
    horizontal = col_x100 - (int32_t)center_col_x100;
    if (col_increases_right == 0U) {
        horizontal = -horizontal;
    }
    return horizontal;
}

uint32_t aim_pulse_for_horizontal(int32_t horizontal_x100,
                                 uint32_t center_col_x100,
                                 uint32_t col_increases_right)
{
    int32_t left_span;
    int32_t right_span;
    int32_t magnitude;
    int32_t span;
    int32_t offset;
    int32_t endpoint;
    if (!aim_config_valid(center_col_x100, col_increases_right)) {
        return AIM_CENTER_US;
    }
    if (horizontal_x100 >= -AIM_DEADBAND_X100 &&
        horizontal_x100 <= AIM_DEADBAND_X100) {
        return AIM_CENTER_US;
    }
    if (col_increases_right != 0U) {
        left_span = (int32_t)center_col_x100;
        right_span = AIM_LAST_COL_X100 - (int32_t)center_col_x100;
    } else {
        left_span = AIM_LAST_COL_X100 - (int32_t)center_col_x100;
        right_span = (int32_t)center_col_x100;
    }
    /* Saturate before negation to avoid overflow on extreme debug inputs. */
    if (horizontal_x100 < -left_span) {
        horizontal_x100 = -left_span;
    }
    if (horizontal_x100 > right_span) {
        horizontal_x100 = right_span;
    }
    if (horizontal_x100 < 0) {
        magnitude = -horizontal_x100;
        span = left_span;
        endpoint = AIM_MIN_US;
    } else {
        magnitude = horizontal_x100;
        span = right_span;
        endpoint = AIM_MAX_US;
    }
    offset = (endpoint - (int32_t)AIM_CENTER_US) *
             (magnitude - AIM_DEADBAND_X100) / (span - AIM_DEADBAND_X100);
    return aim_clamp_us((uint32_t)((int32_t)AIM_CENTER_US + offset));
}
