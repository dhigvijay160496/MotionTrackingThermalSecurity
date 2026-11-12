#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>
#include <stddef.h>

/* Send a Wi-Fi connection request; callback registration occurs only once. */
int wifi_manager_start(void);
bool wifi_manager_is_connected(void);
bool wifi_manager_has_ip(void);
int wifi_manager_get_ip(char *buffer, size_t buffer_size);
bool wifi_manager_connection_failed(void);
int wifi_manager_disconnect(void);
struct wifi_event_debug {
    int event_type;       /* 1 = connect, 2 = disconnect */
    int status;
    int status_code;
    int reason_code;
};

void wifi_manager_get_last_event_debug(
    struct wifi_event_debug *info
);
#endif
