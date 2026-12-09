#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "aim.h"
int main(void)
{
    assert(aim_config_valid(350,1));
    assert(!aim_config_valid(0,1));
    assert(!aim_config_valid(350,2));
    assert(aim_horizontal_from_col(-1,350,1)==0);
    assert(aim_horizontal_from_col(0,350,1)==-350);
    assert(aim_horizontal_from_col(700,350,1)==350);
    assert(aim_horizontal_from_col(0,350,0)==350);
    assert(aim_horizontal_from_col(700,350,0)==-350);
    assert(aim_pulse_for_horizontal(0,350,1)==1500);
    assert(aim_pulse_for_horizontal(-25,350,1)==1500);
    assert(aim_pulse_for_horizontal(25,350,1)==1500);
    assert(aim_pulse_for_horizontal(INT32_MIN,350,1)==1300);
    assert(aim_pulse_for_horizontal(INT32_MAX,350,1)==1700);
    assert(aim_pulse_for_horizontal(-100,350,1)<1500);
    assert(aim_pulse_for_horizontal(100,350,1)>1500);
    assert(aim_pulse_for_horizontal(100,0,1)==1500);
    for (uint32_t center=50;center<=650;center+=50) {
        for (uint32_t direction=0;direction<=1;direction++) {
            int32_t left_col=direction?0:700;
            int32_t right_col=direction?700:0;
            assert(aim_pulse_for_horizontal(aim_horizontal_from_col(left_col,center,direction),center,direction)==1300);
            assert(aim_pulse_for_horizontal(aim_horizontal_from_col(right_col,center,direction),center,direction)==1700);
            for (int i=-1000;i<=1000;i++) {
                uint32_t p=aim_pulse_for_horizontal(i,center,direction);
                assert(p>=1300 && p<=1700);
                if (i>-1000) assert(p>=aim_pulse_for_horizontal(i-1,center,direction));
            }
        }
    }
    puts("PASS aim mapping and configurable column calibration");
    return 0;
}
