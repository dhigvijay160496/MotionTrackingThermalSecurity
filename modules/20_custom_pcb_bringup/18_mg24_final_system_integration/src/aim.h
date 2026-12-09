#ifndef MTS_AIM_H
#define MTS_AIM_H
#include <stdint.h>
/* Only the mechanically verified unloaded range is enabled initially. */
#define AIM_CENTER_US 1500U
#define AIM_MIN_US 1300U
#define AIM_MAX_US 1700U
#define AIM_DEADBAND_X100 25
#define AIM_LEFT_SPAN_X100 220
#define AIM_RIGHT_SPAN_X100 140
/* Viewed from above shaft: clockwise points camera right, if mounted as agreed.
 * Verify on the actual assembly. Set 0 if orientation reverses that mapping. */
#define AIM_RIGHT_DECREASES_PULSE 1
uint32_t aim_clamp_us(uint32_t requested_us);
uint32_t aim_pulse_for_horizontal(int32_t horizontal_x100);
#endif
