
#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/sys/atomic.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "wifi_config.h"
#include "wifi_manager.h"

/* Wi-Fi interface used by the ESP32-S3 */
static struct net_if *wifi_interface;

/* State shared with network event callbacks */
static atomic_t wifi_connected = ATOMIC_INIT(0);
static atomic_t ip_ready = ATOMIC_INIT(0);
/* Diagnostic information */
static atomic_t connect_event_count = ATOMIC_INIT(0);

/* -999 means no connection result received yet. */
static atomic_t last_connect_status = ATOMIC_INIT(-999);


static atomic_t all_wifi_events = ATOMIC_INIT(0);
static atomic_t mismatched_interface_events = ATOMIC_INIT(0);

/* Network event callback structure */
static struct net_mgmt_event_callback wifi_callback;

static struct net_mgmt_event_callback ipv4_callback;

/* --------------------------------------------------
 * Network event handler
 *
 * Called by Zephyr when Wi-Fi or DHCP state changes.
 * No UART printing is done here.
 * -------------------------------------------------- */
static void wifi_event_handler(
    struct net_mgmt_event_callback *callback,
    uint64_t event,
    struct net_if *interface)
{
    atomic_inc(&all_wifi_events);

    if (interface != wifi_interface) {
        atomic_inc(&mismatched_interface_events);
        return;
    }

    if (event == NET_EVENT_WIFI_CONNECT_RESULT) {

        const struct wifi_status *status =
            (const struct wifi_status *)callback->info;
        
        atomic_inc(&connect_event_count);

        if (status != NULL) {
            atomic_set(&last_connect_status, status->status);
        } else {
            atomic_set(&last_connect_status, -999);
        }

        if (status != NULL && status->status == 0) {

            atomic_set(&wifi_connected, 1);

        } else {

            atomic_set(&wifi_connected, 0);
            atomic_set(&ip_ready, 0);
        }
    }

    else if (event == NET_EVENT_WIFI_DISCONNECT_RESULT) {

        atomic_set(&wifi_connected, 0);
        atomic_set(&ip_ready, 0);
    }

    else if (event == NET_EVENT_IPV4_DHCP_BOUND) {

        atomic_set(&ip_ready, 1);
    }
}

/* --------------------------------------------------
 * Start automatic Wi-Fi connection
 * -------------------------------------------------- */
int wifi_manager_start(void)
{
    int result;

    size_t ssid_length;
    size_t password_length;

    struct wifi_connect_req_params connect_params = {0};

    ssid_length = strlen(WIFI_SSID);
    password_length = strlen(WIFI_PASSWORD);

    /* Check that the configuration is valid. */
    if (ssid_length == 0 || ssid_length > 32) {
        return -EINVAL;
    }

    if (password_length < 8 || password_length > 63) {
        return -EINVAL;
    }

    if (strcmp(WIFI_PASSWORD,
               "REPLACE_WITH_YOUR_WIFI_PASSWORD") == 0) {
        return -EINVAL;
    }

    /* Find the Wi-Fi station interface. */
    wifi_interface = net_if_get_wifi_sta();

    if (wifi_interface == NULL) {
        return -ENODEV;
    }


    /*
    * Register Wi-Fi events.
    *
    * These events belong to the Wi-Fi network
    * management layer.
    */
    net_mgmt_init_event_callback(
        &wifi_callback,
        wifi_event_handler,
        NET_EVENT_WIFI_CONNECT_RESULT |
        NET_EVENT_WIFI_DISCONNECT_RESULT
    );

    net_mgmt_add_event_callback(&wifi_callback);


    /*
    * Register IPv4 events separately.
    *
    * DHCP events belong to a different
    * network management layer.
    */
    net_mgmt_init_event_callback(
        &ipv4_callback,
        wifi_event_handler,
        NET_EVENT_IPV4_DHCP_BOUND
    );

    net_mgmt_add_event_callback(&ipv4_callback);

    /* Prepare the connection request. */
    connect_params.ssid = (const uint8_t *)WIFI_SSID;

    connect_params.ssid_length =
        (uint8_t)ssid_length;

    connect_params.psk = (const uint8_t *)WIFI_PASSWORD;

    connect_params.psk_length =
        (uint8_t)password_length;

    connect_params.security = WIFI_SECURITY;

    connect_params.channel = WIFI_CHANNEL_ANY;

    connect_params.band = WIFI_FREQ_BAND_UNKNOWN;
    connect_params.channel = WIFI_CHANNEL_ANY;
    connect_params.mfp = WIFI_MFP_OPTIONAL;
    connect_params.bandwidth = WIFI_FREQ_BANDWIDTH_20MHZ;
    connect_params.eap_ver = 1;    

    /* Send the connection request to Zephyr. */
    result = net_mgmt(
        NET_REQUEST_WIFI_CONNECT,
        wifi_interface,
        &connect_params,
        sizeof(connect_params)
    );

    return result;
}

/* --------------------------------------------------
 * Return the current Wi-Fi connection state
 * -------------------------------------------------- */
bool wifi_manager_is_connected(void)
{
    return atomic_get(&wifi_connected) != 0;
}

/* --------------------------------------------------
 * Check whether DHCP provided an IPv4 address
 * -------------------------------------------------- */
bool wifi_manager_has_ip(void)
{
    if (atomic_get(&ip_ready) == 0) {
        return false;
    }

    return net_if_ipv4_get_global_addr(
        wifi_interface,
        NET_ADDR_PREFERRED
    ) != NULL;
}

/* --------------------------------------------------
 * Convert the IPv4 address into a readable string
 * -------------------------------------------------- */
int wifi_manager_get_ip(
    char *buffer,
    size_t buffer_size)
{
    struct net_in_addr *address;

    if (wifi_interface == NULL ||
        buffer == NULL ||
        buffer_size == 0) {
        return -EINVAL;
    }

    address = net_if_ipv4_get_global_addr(
        wifi_interface,
        NET_ADDR_PREFERRED
    );

    if (address == NULL) {
        return -EADDRNOTAVAIL;
    }

    if (net_addr_ntop(
            AF_INET,
            address,
            buffer,
            buffer_size) == NULL) {
        return -EINVAL;
    }

    return 0;
}

int wifi_manager_get_connect_event_count(void)
{
    return (int)atomic_get(&connect_event_count);
}

int wifi_manager_get_last_connect_status(void)
{
    return (int)atomic_get(&last_connect_status);
}


/* Read the Wi-Fi driver's actual connection state. */
int wifi_manager_get_driver_state(void)
{
    struct wifi_iface_status status = {0};
    int result;

    if (wifi_interface == NULL) {
        return -ENODEV;
    }

    result = net_mgmt(
        NET_REQUEST_WIFI_IFACE_STATUS,
        wifi_interface,
        &status,
        sizeof(status)
    );

    if (result != 0) {
        return result;
    }

    return status.state;
}

/* Check whether the network link is active. */
bool wifi_manager_carrier_on(void)
{
    if (wifi_interface == NULL) {
        return false;
    }

    if (!net_if_is_up(wifi_interface)) {
        return false;
    }

    if (net_if_is_dormant(wifi_interface)) {
        return false;
    }

    return true;
}

/* Check IPv4 without depending on our DHCP event flag. */
bool wifi_manager_has_ipv4_address(void)
{
    struct net_in_addr *address;

    if (wifi_interface == NULL) {
        return false;
    }

    address = net_if_ipv4_get_global_addr(
        wifi_interface,
        NET_ADDR_PREFERRED
    );

    return address != NULL;
}



int wifi_manager_get_all_event_count(void)
{
    return (int)atomic_get(&all_wifi_events);
}

int wifi_manager_get_mismatched_event_count(void)
{
    return (int)atomic_get(&mismatched_interface_events);
}

int wifi_manager_get_driver_ssid_length(void)
{
    struct wifi_iface_status status = {0};
    int result;

    if (wifi_interface == NULL) {
        return -ENODEV;
    }

    result = net_mgmt(
        NET_REQUEST_WIFI_IFACE_STATUS,
        wifi_interface,
        &status,
        sizeof(status)
    );

    if (result != 0) {
        return result;
    }

    return (int)status.ssid_len;
}
