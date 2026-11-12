#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>
#include <stddef.h>

/* Send a Wi-Fi connection request; callback registration occurs only once. */
int wifi_manager_start(void);
bool wifi_manager_is_connected(void);
bool wifi_manager_has_ip(void);
int wifi_manager_get_ip(char *buffer, size_t buffer_size);

#endif
