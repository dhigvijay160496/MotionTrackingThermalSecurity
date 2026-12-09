#pragma once
#include <stdbool.h>
struct device {int unused;};
extern const struct device mock_device;
#define DEVICE_DT_GET(x) (&mock_device)
static inline bool device_is_ready(const struct device *d){return d!=0;}
