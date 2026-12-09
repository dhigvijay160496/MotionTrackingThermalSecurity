/* Test manual rail sequencing, forbidden overlap, full manual event and cancel.
 * Mocked time/GPIO, no real board or Zephyr scheduling. */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#define main firmware_main
#include "../src/main.c"
#undef main
const struct device mock_ports[2]={{0},{1}};
static int pins[2][16];
static int64_t now_ms;
static int phase;
static int64_t request_at=-1, servo_cut_at=-1000, camera_cut_at=-1000;
static jmp_buf done;
static uint32_t test_rejects;
int64_t k_uptime_get(void){return now_ms;}
int gpio_pin_configure(const struct device *d,int p,int f){(void)f;pins[d->id][p]=0;return 0;}
int gpio_pin_set(const struct device *d,int p,int v){
    if (d->id==1 && p==SERVO_REG_PIN && !v && pins[1][p]) servo_cut_at=now_ms;
    if (d->id==0 && p==CAM_REG_PIN && !v && pins[0][p]) camera_cut_at=now_ms;
    if (v && d->id==1 && p==SERVO_REG_PIN) assert(!pins[0][CAM_REG_PIN] && now_ms-camera_cut_at>=1000);
    if (v && d->id==0 && p==CAM_REG_PIN) assert(!pins[1][SERVO_REG_PIN] && !pins[1][SERVO_SW_PIN] && !pins[1][SERVO_PWM_PIN] && now_ms-servo_cut_at>=1000);
    if (v && d->id==1 && p==SERVO_SW_PIN) assert(pins[1][SERVO_REG_PIN]);
    if (v && d->id==1 && p==SERVO_PWM_PIN) assert(pins[1][SERVO_SW_PIN]);
    if (v && d->id==0 && p==CAM_SW_PIN) assert(pins[0][CAM_REG_PIN]);
    if (v && d->id==0 && p==TRIGGER_PIN) assert(pins[0][CAM_SW_PIN]);
    pins[d->id][p]=v;return 0;
}
int gpio_pin_get(const struct device*d,int p){(void)d;(void)p;return request_at>=0 && now_ms-request_at>=1000 && now_ms-request_at<1500;}
void k_busy_wait(uint32_t us){assert(us>=1300 && us<=1700);now_ms+=us/1000;}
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
void start_sensor_acquisition(void){}
bool get_sensor_snapshot(struct sensor_snapshot *out){(void)out;return false;}
static void cmd(uint32_t c){trigger_debug[POWER_COMMAND]=c;}
void k_msleep(int32_t ms){
    now_ms+=ms;assert(now_ms<100000);
    switch(phase){
    case 0: cmd(3);phase++;break;
    case 1: assert(auto_debug[AUTO_MODE]==0);manual_debug[MANUAL_PULSE]=1200;cmd(9);phase++;break;
    case 2: if(manual_debug[MANUAL_STAGE]==3){assert(pulse_us==1300);test_rejects=manual_debug[MANUAL_REJECTS];cmd(1);phase++;}break;
    case 3: assert(!pins[0][CAM_REG_PIN]);assert(manual_debug[MANUAL_REJECTS]>test_rejects);manual_debug[MANUAL_PULSE]=1800;cmd(12);phase++;break;
    case 4: assert(pulse_us==1700);cmd(10);phase++;break;
    case 5: assert(!pins[1][SERVO_REG_PIN]);if(now_ms-servo_cut_at>=1000){cmd(13);phase++;}break;
    case 6: if(trigger_debug[POWER_STATE]==5){test_rejects=manual_debug[MANUAL_REJECTS];cmd(9);phase++;}break;
    case 7: assert(!pins[1][SERVO_REG_PIN]);assert(manual_debug[MANUAL_REJECTS]>test_rejects);cmd(14);phase++;break;
    case 8: assert(!pins[0][CAM_REG_PIN]);if(now_ms-camera_cut_at>=1000){manual_debug[MANUAL_PULSE]=1500;cmd(11);phase++;}break;
    case 9: if(trigger_debug[REQUEST_PENDING]&&request_at<0)request_at=now_ms;
            if(auto_debug[AUTO_SUCCESS]==1){assert(auto_debug[AUTO_MODE]==0);assert(!pins[0][CAM_REG_PIN]&&!pins[1][SERVO_REG_PIN]);cmd(9);phase++;}break;
    case 10: /* camera just shut down; request should be blocked by guard */
             assert(!pins[1][SERVO_REG_PIN]);if(now_ms-camera_cut_at>=1000){cmd(9);phase++;}break;
    case 11: if(manual_debug[MANUAL_STAGE]==3){cmd(3);phase++;}break;
    case 12: assert(!pins[0][CAM_REG_PIN]&&!pins[1][SERVO_REG_PIN]&&!pins[1][SERVO_PWM_PIN]);assert(manual_debug[MANUAL_STAGE]==0);longjmp(done,1);break;
    }
}
int main(void){if(setjmp(done)==0)firmware_main();else{puts("PASS manual power interlock, pulse clamp, manual capture, cooldown and cancel");return 0;}return 1;}
