#include "aim.h"

uint32_t aim_clamp_us(uint32_t requested_us)
{
    if (requested_us < AIM_MIN_US) { return AIM_MIN_US; }
    if (requested_us > AIM_MAX_US) { return AIM_MAX_US; }
    return requested_us;
}

uint32_t aim_pulse_for_horizontal(int32_t horizontal_x100)
{
    int32_t magnitude;
    int32_t span;
    int32_t offset;
    uint32_t endpoint;
    if (horizontal_x100 >= -AIM_DEADBAND_X100 &&
        horizontal_x100 <= AIM_DEADBAND_X100) {
        return AIM_CENTER_US;
    }
    /* Saturate before negation/multiplication, including out-of-range inputs. */
    if (horizontal_x100 < -AIM_LEFT_SPAN_X100) {
        horizontal_x100 = -AIM_LEFT_SPAN_X100;
    }
    if (horizontal_x100 > AIM_RIGHT_SPAN_X100) {
        horizontal_x100 = AIM_RIGHT_SPAN_X100;
    }
    if (horizontal_x100 < 0) {
        magnitude = -horizontal_x100;
        span = AIM_LEFT_SPAN_X100;
        endpoint = AIM_RIGHT_DECREASES_PULSE ? AIM_MAX_US : AIM_MIN_US;
    } else {
        magnitude = horizontal_x100;
        span = AIM_RIGHT_SPAN_X100;
        endpoint = AIM_RIGHT_DECREASES_PULSE ? AIM_MIN_US : AIM_MAX_US;
    }
    offset = ((int32_t)endpoint - (int32_t)AIM_CENTER_US) *
             (magnitude - AIM_DEADBAND_X100) / (span - AIM_DEADBAND_X100);
    return aim_clamp_us((uint32_t)((int32_t)AIM_CENTER_US + offset));
}
