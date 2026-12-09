#pragma once
#include <stdint.h>
#define BIT(n) (1U<<(n))
#define K_FOREVER 0
#define K_MUTEX_DEFINE(n) int n
struct k_event {int unused;};
int64_t k_uptime_get(void);
uint32_t k_uptime_get_32(void);
void k_msleep(int32_t ms);
int k_mutex_lock(int *m,int t);
int k_mutex_unlock(int *m);
uint32_t k_event_test(struct k_event *e,uint32_t mask);
