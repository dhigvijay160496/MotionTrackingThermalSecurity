#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "aim.h"
int main(void)
{
    assert(aim_pulse_for_horizontal(0)==1500);
    assert(aim_pulse_for_horizontal(-25)==1500);
    assert(aim_pulse_for_horizontal(25)==1500);
    assert(aim_pulse_for_horizontal(-220)==1700);
    assert(aim_pulse_for_horizontal(140)==1300);
    assert(aim_pulse_for_horizontal(INT32_MIN)==1700);
    assert(aim_pulse_for_horizontal(INT32_MAX)==1300);
    assert(aim_pulse_for_horizontal(-100)>1500);
    assert(aim_pulse_for_horizontal(100)<1500);
    for (int i=-1000;i<=1000;i++) {
        assert(aim_pulse_for_horizontal(i)>=1300 && aim_pulse_for_horizontal(i)<=1700);
        if (i>-1000) assert(aim_pulse_for_horizontal(i)<=aim_pulse_for_horizontal(i-1));
    }
    puts("PASS aim mapping");
    return 0;
}
