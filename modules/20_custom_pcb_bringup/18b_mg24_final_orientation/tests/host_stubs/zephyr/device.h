#ifndef MOCK_DEVICE_H
#define MOCK_DEVICE_H
#include <stdbool.h>
struct device {int id;};
extern const struct device mock_ports[2];
#define DEVICE_DT_GET(n) (&mock_ports[n])
static inline bool device_is_ready(const struct device *d) {return d != 0;}
#endif
