#ifndef MTS_AIM_H
#define MTS_AIM_H
#include <stdint.h>
#include <stdbool.h>
/* Only the mechanically verified unloaded range is enabled initially. */
#define AIM_CENTER_US 1500U
#define AIM_MIN_US 1300U
#define AIM_MAX_US 1700U
#define AIM_DEADBAND_X100 25
#define AIM_DEFAULT_CENTER_COL_X100 318
#define AIM_DEFAULT_COL_INCREASES_RIGHT 1U
#define AIM_MIN_CENTER_COL_X100 50
#define AIM_MAX_CENTER_COL_X100 650
#define AIM_LAST_COL_X100 700
/* All left/right labels use the PCB front view in the agreed mounting sketch.
 * Lower pulse = clockwise = image-left; higher = anticlockwise = image-right.
 * The default column direction must be verified on the actual mounted sensor. */
uint32_t aim_clamp_us(uint32_t requested_us);
bool aim_config_valid(uint32_t center_col_x100, uint32_t col_increases_right);
int32_t aim_horizontal_from_col(int32_t col_x100, uint32_t center_col_x100,
                               uint32_t col_increases_right);
uint32_t aim_pulse_for_horizontal(int32_t horizontal_x100,
                                 uint32_t center_col_x100,
                                 uint32_t col_increases_right);
#endif
