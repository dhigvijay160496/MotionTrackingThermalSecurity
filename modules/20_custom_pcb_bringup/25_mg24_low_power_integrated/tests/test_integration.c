/* Host-only simulated time, GPIO, and sensor snapshots. Not a Zephyr build. */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#define main firmware_main
#include "../src/main.c"
#undef main

const struct device mock_ports[2] = {{0},{1}};
static int pins[2][16];
static int64_t now_ms;
static int scenario;
static int target_side;
static int direction = 1;
static int phase;
static bool boot_test;
static int64_t pending_since = -1;
static jmp_buf done;
static bool saw_aim;
static uint32_t held_pulse;

int64_t k_uptime_get(void) {return now_ms;}
int gpio_pin_configure(const struct device *d, int pin, int flags)
{ (void)flags; pins[d->id][pin]=0; return 0; }
int gpio_pin_set(const struct device *d, int pin, int value)
{
    pins[d->id][pin]=value;
    if (value && d->id == 1 && pin == SERVO_SW_PIN) {
        assert(pins[1][SERVO_REG_PIN]);
    }
    if (value && d->id == 1 && pin == SERVO_PWM_PIN) {
        assert(pins[1][SERVO_SW_PIN]);
    }
    if (value && d->id == 0 && pin == CAM_REG_PIN) {
        assert(saw_aim);
        /* Servo must be completely unpowered before camera power starts. */
        assert(!pins[1][SERVO_REG_PIN] && !pins[1][SERVO_SW_PIN] && !pins[1][SERVO_PWM_PIN]);
    }
    if (value && d->id == 0 && pin == CAM_SW_PIN) {
        assert(pins[0][CAM_REG_PIN]);
    }
    if (value && d->id == 0 && pin == TRIGGER_PIN) {
        assert(pins[0][CAM_SW_PIN] && saw_aim);
    }
    return 0;
}
int gpio_pin_get(const struct device *d, int pin)
{
    (void)d; (void)pin;
    if (pending_since >= 0) {
        int64_t t = now_ms - pending_since;
        if ((scenario == 0 || scenario == 5) && t >= 1000 && t < 1500) return 1;
        if ((scenario == 3 || scenario == 5) && t >= 500 && t < 550) return 1;
        if (scenario == 4 && t >= 500 && t < 2500) return 1;
    }
    return 0;
}
void k_busy_wait(uint32_t us)
{
    assert(us >= AIM_MIN_US && us <= AIM_MAX_US);
    if (auto_debug[AUTO_STATE] == 9) saw_aim = true;
    assert(!pins[0][CAM_REG_PIN]); /* no PWM while camera/ESP32 is powered */
    held_pulse = us;
    now_ms += us / 1000;
}
#ifdef CONFIG_PM
/* Mock PM only: exercise notification and wait paths, not real MCU sleep. */
static struct pm_notifier *mock_pm;
void pm_notifier_register(struct pm_notifier *n) { mock_pm = n; }
void wait_for_sensor_update(int32_t timeout_ms)
{
    assert(mock_pm != NULL);
    assert(timeout_ms > 0 && timeout_ms <= 500);
    assert(trigger_debug[POWER_STATE] == 0 && servo_debug[SERVO_STATE] == 0);
    mock_pm->state_entry(PM_STATE_SUSPEND_TO_IDLE);
    mock_pm->state_exit(PM_STATE_SUSPEND_TO_IDLE);
    k_msleep(timeout_ms);
}
#endif
void start_sensor_acquisition(void) {}
bool get_sensor_snapshot(struct sensor_snapshot *out)
{
    memset(out, 0, sizeof(*out));
    out->sequence = (uint32_t)(now_ms / 2000) + 1;
    out->timestamp_ms = now_ms - now_ms % 2000;
    out->thermal_valid = true;
    out->distance_valid = true;
    out->distance_mm = 450;
    for (int i=0;i<64;i++) out->pixels[i]=100;
    if (phase==2) {
        /* Simulated left, center or right thermal target in new PCB orientation. */
        int col = target_side < 0 ? (direction ? 0 : 7) : (direction ? 7 : 0);
        for (int row=2;row<6;row++) {
            if (target_side==0) {
                out->pixels[row*8+3]=120;
                if (!boot_test) out->pixels[row*8+4]=120;
            } else {
                out->pixels[row*8+col]=120;
            }
        }
    }
    return true;
}
void k_msleep(int32_t ms)
{
    assert(ms > 0);
    now_ms += ms;
    assert(now_ms < 450000);
    if (phase == 0 && boot_test) {
        assert(!pins[0][CAM_REG_PIN] && !pins[1][SERVO_REG_PIN]);
        assert(aim_config[AIM_ACTIVE_CENTER]==318);
        assert(aim_config[AIM_ACTIVE_DIRECTION]==1);
        if (auto_debug[AUTO_MODE]==2) {
            assert(auto_debug[CAL_FRAMES]==10 && auto_debug[AUTO_STATE]==2);
            phase=2;
        }
    } else if (phase == 0) {
        aim_config[AIM_REQUEST_CENTER]=350;
        aim_config[AIM_REQUEST_DIRECTION]=(uint32_t)direction;
        trigger_debug[POWER_COMMAND]=7; phase=1;
    }
    else if (phase==1 && auto_debug[AUTO_STATE]==2 && auto_debug[THERMAL_VALID]) {
        trigger_debug[POWER_COMMAND]=8;
        phase=3;
    } else if (phase==3 && auto_debug[AUTO_MODE]==2) phase=2;
    if (trigger_debug[REQUEST_PENDING] && pending_since<0) pending_since=now_ms;
    if (scenario==2 && trigger_debug[REQUEST_PENDING]) {
        trigger_debug[POWER_COMMAND]=3;
    }
    if (scenario==2 && pending_since>=0 && auto_debug[AUTO_MODE]==0) {
        assert(trigger_debug[LAST_RESULT]==4 && !trigger_debug[REQUEST_PENDING]);
        assert(!pins[0][CAM_REG_PIN] && !pins[0][CAM_SW_PIN]);
        assert(!pins[1][SERVO_REG_PIN] && !pins[1][SERVO_SW_PIN] && !pins[1][SERVO_PWM_PIN]);
        longjmp(done,1);
    }
    if (auto_debug[AUTO_STATE]==6 && phase==2) {
        assert(auto_debug[EVENT_COUNT]==1);
        assert(servo_debug[SERVO_AIM_COUNT]==1 && servo_debug[SERVO_CENTER_COUNT]==0);
        assert(aim_config[AIM_ACTIVE_DIRECTION]==(uint32_t)direction);
        int32_t target=(int32_t)servo_debug[SERVO_TARGET_X];
        if (target_side<0) assert(target<0 && held_pulse==AIM_MIN_US);
        else if (target_side>0) assert(target>0 && held_pulse==AIM_MAX_US);
        else assert(target>=-AIM_DEADBAND_X100 && target<=AIM_DEADBAND_X100 && held_pulse==AIM_CENTER_US);
        assert(!pins[0][CAM_REG_PIN] && !pins[0][CAM_SW_PIN]);
        assert(!pins[1][SERVO_REG_PIN] && !pins[1][SERVO_SW_PIN] && !pins[1][SERVO_PWM_PIN]);
        assert(trigger_debug[TRIGGER_COUNT]==1 && !trigger_debug[REQUEST_PENDING]);
        if (scenario==0 || scenario==5) {
            assert(auto_debug[AUTO_SUCCESS]==1 && auto_debug[AUTO_FAILURE]==0);
            assert(trigger_debug[ACK_COUNT]==1 && trigger_debug[LAST_RESULT]==2);
        } else {
            assert(auto_debug[AUTO_FAILURE]==1 && auto_debug[AUTO_SUCCESS]==0);
            assert(trigger_debug[TIMEOUT_COUNT]==1 && trigger_debug[LAST_RESULT]==3);
        }
        /* Keep target present a further 8 seconds to test duplicate suppression. */
        static int64_t lockout_since = -1;
        if (lockout_since<0) lockout_since=now_ms;
        assert(auto_debug[EVENT_COUNT]==1);
        if (now_ms-lockout_since>=8000) phase=4;
    }
    if (phase==4 && auto_debug[AUTO_STATE]==2) {
        assert(auto_debug[EVENT_COUNT]==1);
        longjmp(done,1);
    }
}
int main(int argc,char **argv)
{
    scenario=argc>1?atoi(argv[1]):0;
    target_side=argc>2?atoi(argv[2]):-1;
    direction=argc>3?atoi(argv[3]):1;
    boot_test=argc>4 && atoi(argv[4])!=0;
    if (boot_test) assert(direction==1);
    if (setjmp(done)==0) firmware_main();
    else { printf("PASS integration scenario %d, side %d, direction %d, simulated %lld ms\n",scenario,target_side,direction,(long long)now_ms); return 0; }
    return 1;
}
