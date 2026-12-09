#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/sys/atomic.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "wifi_config.h"
#include "wifi_manager.h"

static struct net_if *wifi_interface;
static struct net_mgmt_event_callback wifi_events;
static struct net_mgmt_event_callback ipv4_events;
static bool callbacks_registered;
static atomic_t wifi_connected = ATOMIC_INIT(0);
static atomic_t ip_ready = ATOMIC_INIT(0);
static atomic_t connection_failed = ATOMIC_INIT(0);
static atomic_t last_event_type = ATOMIC_INIT(0);
static atomic_t last_event_status = ATOMIC_INIT(-999);
static atomic_t last_status_code = ATOMIC_INIT(-1);
static atomic_t last_reason_code = ATOMIC_INIT(-1);

static void network_event_handler(struct net_mgmt_event_callback *callback,
                                  uint64_t event, struct net_if *interface)
{
    if (interface != wifi_interface) {
        return;
    }


    /* Record Wi-Fi events for startup diagnostics. */
    if (event == NET_EVENT_WIFI_CONNECT_RESULT ||
        event == NET_EVENT_WIFI_DISCONNECT_RESULT) {

        const struct wifi_status *status =
            (const struct wifi_status *)callback->info;

        atomic_set(
            &last_event_type,
            event == NET_EVENT_WIFI_CONNECT_RESULT ? 1 : 2
        );

        atomic_set(&last_event_status, -999);
        atomic_set(&last_status_code, -1);
        atomic_set(&last_reason_code, -1);

        if (status != NULL &&
            callback->info_length >= sizeof(int)) {

            atomic_set(&last_event_status, status->status);

            if (callback->info_length >= sizeof(*status)) {
                atomic_set(&last_status_code, status->status_code);
                atomic_set(&last_reason_code, status->reason_code);
            }
        }
    }


    if (event == NET_EVENT_WIFI_CONNECT_RESULT) {

        const struct wifi_status *status =
            (const struct wifi_status *)callback->info;

        if (status != NULL && status->status == 0) {
            atomic_set(&wifi_connected, 1);
            atomic_set(&connection_failed, 0);
        } else {
            atomic_set(&wifi_connected, 0);
            atomic_set(&ip_ready, 0);
            atomic_set(&connection_failed, 1);
        }

    } else if (event == NET_EVENT_WIFI_DISCONNECT_RESULT) {

        atomic_set(&wifi_connected, 0);
        atomic_set(&ip_ready, 0);
        atomic_set(&connection_failed, 1);

    } else if (event == NET_EVENT_IPV4_DHCP_BOUND) {

        atomic_set(&ip_ready, 1);
    }
}

int wifi_manager_start(void)
{
    size_t ssid_length = strlen(WIFI_SSID);
    size_t password_length = strlen(WIFI_PASSWORD);
    struct wifi_connect_req_params params = {0};

    if (ssid_length == 0U || ssid_length > 32U ||
        password_length < 8U || password_length > 63U ||
        strcmp(WIFI_PASSWORD, "REPLACE_WITH_YOUR_WIFI_PASSWORD") == 0) {
        return -EINVAL;
    }

    if (wifi_interface == NULL) {
        wifi_interface = net_if_get_wifi_sta();
    }
    if (wifi_interface == NULL) {
        return -ENODEV;
    }

    if (!callbacks_registered) {
        /* Wi-Fi and IPv4 events require separate callback registrations. */
        net_mgmt_init_event_callback(&wifi_events, network_event_handler,
                                     NET_EVENT_WIFI_CONNECT_RESULT |
                                     NET_EVENT_WIFI_DISCONNECT_RESULT);
        net_mgmt_add_event_callback(&wifi_events);
        net_mgmt_init_event_callback(&ipv4_events, network_event_handler,
                                     NET_EVENT_IPV4_DHCP_BOUND);
        net_mgmt_add_event_callback(&ipv4_events);
        callbacks_registered = true;
    }

    params.ssid = (const uint8_t *)WIFI_SSID;
    params.ssid_length = (uint8_t)ssid_length;
    params.psk = (const uint8_t *)WIFI_PASSWORD;
    params.psk_length = (uint8_t)password_length;
    params.security = WIFI_SECURITY;
    params.band = WIFI_FREQ_BAND_UNKNOWN;
    params.channel = WIFI_CHANNEL_ANY;
    params.mfp = WIFI_MFP_OPTIONAL;
    params.bandwidth = WIFI_FREQ_BANDWIDTH_20MHZ;
    params.eap_ver = 1;   /* Preserve fields tested with WPA-auto-personal. */

    int result;

    atomic_set(&connection_failed, 0);

    result = net_mgmt(
        NET_REQUEST_WIFI_CONNECT,
        wifi_interface,
        &params,
        sizeof(params)
    );

    if (result != 0) {
        atomic_set(&connection_failed, 1);
    }

    return result;
}

bool wifi_manager_is_connected(void)
{
    return atomic_get(&wifi_connected) != 0;
}

bool wifi_manager_has_ip(void)
{
    if (wifi_interface == NULL || atomic_get(&ip_ready) == 0 ||
        atomic_get(&wifi_connected) == 0) {
        return false;
    }
    return net_if_ipv4_get_global_addr(wifi_interface, NET_ADDR_PREFERRED) != NULL;
}

int wifi_manager_get_ip(char *buffer, size_t buffer_size)
{
    struct net_in_addr *address;

    if (wifi_interface == NULL || buffer == NULL || buffer_size == 0U) {
        return -EINVAL;
    }

    address = net_if_ipv4_get_global_addr(wifi_interface, NET_ADDR_PREFERRED);
    if (address == NULL) {
        return -EADDRNOTAVAIL;
    }
    if (net_addr_ntop(NET_AF_INET, address, buffer, buffer_size) == NULL) {
        return -EINVAL;
    }
    return 0;
}

bool wifi_manager_connection_failed(void)
{
    return atomic_get(&connection_failed) != 0;
}

int wifi_manager_disconnect(void)
{
    if (wifi_interface == NULL) {
        return -ENODEV;
    }

    return net_mgmt(
        NET_REQUEST_WIFI_DISCONNECT,
        wifi_interface,
        NULL,
        0
    );
}

void wifi_manager_get_last_event_debug(
    struct wifi_event_debug *info)
{
    if (info == NULL) {
        return;
    }

    info->event_type = atomic_get(&last_event_type);
    info->status = atomic_get(&last_event_status);
    info->status_code = atomic_get(&last_status_code);
    info->reason_code = atomic_get(&last_reason_code);
}