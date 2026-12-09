#ifndef TEST_PM_H
#define TEST_PM_H
enum pm_state { PM_STATE_ACTIVE, PM_STATE_RUNTIME_IDLE, PM_STATE_SUSPEND_TO_IDLE };
struct pm_notifier { void (*state_entry)(enum pm_state); void (*state_exit)(enum pm_state); };
void pm_notifier_register(struct pm_notifier *notifier);
#endif
