
#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>
#include <stddef.h>

int wifi_manager_start(void);

bool wifi_manager_is_connected(void);

bool wifi_manager_has_ip(void);

int wifi_manager_get_ip(char *buffer, size_t buffer_size);

int wifi_manager_get_connect_event_count(void);

int wifi_manager_get_last_connect_status(void);

int wifi_manager_get_driver_state(void);

bool wifi_manager_carrier_on(void);

bool wifi_manager_has_ipv4_address(void);

int wifi_manager_get_all_event_count(void);

int wifi_manager_get_mismatched_event_count(void);

int wifi_manager_get_driver_ssid_length(void);

#endif
