#ifndef WIFI_CONFIG_H
#define WIFI_CONFIG_H

/* NOTE: use the same WIFI_SECURITY symbol as your working private header.
 * For Zephyr 4.5.x this constant is defined by wifi_mgmt.h.
 */
#include <zephyr/net/wifi_mgmt.h>

#define WIFI_SSID "YOUR_WIFI_SSID"
#define WIFI_PASSWORD "REPLACE_WITH_YOUR_WIFI_PASSWORD"
#define WIFI_SECURITY WIFI_SECURITY_TYPE_WPA_AUTO_PERSONAL

#endif
