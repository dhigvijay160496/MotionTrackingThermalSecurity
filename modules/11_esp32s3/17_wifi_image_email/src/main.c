
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/net/socket.h>

#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>

#include "wifi_manager.h"
#include "https_client.h"

#include "time_sync.h"
#include "image_data.h"
#include "image_base64.h"
#include "gmail_client.h"

#define INPUT_BUFFER_SIZE 64

#define AUTO_WIFI_DELAY_MS 30000

/* Use the UART connected to our COM9 interface. */
#define UART_NODE DT_CHOSEN(zephyr_console)

static const struct device *uart_device =
    DEVICE_DT_GET(UART_NODE);

static char input_buffer[INPUT_BUFFER_SIZE];

static int input_length = 0;

static bool wifi_request_sent = false;


struct base64_test_stats {
    size_t total_bytes;
    size_t blocks;

    char first[13];
    size_t first_length;

    char last[13];
    size_t last_length;
};

/*
 * Inspect encoded output without printing
 * the entire 51 KB Base64 string.
 */
static int base64_test_output(
    const char *data,
    size_t length,
    void *context)
{
    struct base64_test_stats *stats = context;

    size_t copy_length;
    size_t keep_length;

    /* Save the first 12 encoded characters. */
    if (stats->first_length < 12) {

        copy_length = 12 - stats->first_length;

        if (copy_length > length) {
            copy_length = length;
        }

        memcpy(
            stats->first + stats->first_length,
            data,
            copy_length
        );

        stats->first_length += copy_length;
        stats->first[stats->first_length] = '\0';
    }

    /* Keep the last 12 encoded characters. */
    if (length >= 12) {

        memcpy(
            stats->last,
            data + length - 12,
            12
        );

        stats->last_length = 12;

    } else {

        keep_length = stats->last_length;

        if (keep_length + length > 12) {
            keep_length = 12 - length;
        }

        memmove(
            stats->last,
            stats->last +
                stats->last_length - keep_length,
            keep_length
        );

        memcpy(
            stats->last + keep_length,
            data,
            length
        );

        stats->last_length = keep_length + length;
    }

    stats->last[stats->last_length] = '\0';

    stats->total_bytes += length;
    stats->blocks++;

    return 0;
}


/* ---------------------------------------------------
 * Function: serial_write_char
 *
 * Send one character through UART.
 * --------------------------------------------------- */
static void serial_write_char(char character)
{
    uart_poll_out(uart_device, character);
}

/* ---------------------------------------------------
 * Function: serial_write
 *
 * Send a string through UART.
 * Convert newline into CR + LF.
 * --------------------------------------------------- */
static void serial_write(const char *message)
{
    int index = 0;

    while (message[index] != '\0') {

        if (message[index] == '\n') {
            serial_write_char('\r');
        }

        serial_write_char(message[index]);

        index++;
    }
}

/* ---------------------------------------------------
 * Function: show_menu
 * --------------------------------------------------- */
static void show_menu(void)
{
    serial_write("\n");
    serial_write("Available Commands:\n");
    serial_write("-----------------------------\n");
    serial_write("help    - Display commands\n");
    serial_write("status  - Show system status\n");
    serial_write("ping    - Test UART response\n");
    serial_write("connect - Connect to configured Wi-Fi\n");
    serial_write("dns     - Test DNS resolution\n");
    serial_write("https   - Test secure HTTPS connection\n");
    serial_write("time    - Synchronize system clock\n");
    serial_write("image   - Check stored JPEG image\n");
    serial_write("base64  - Test JPEG Base64 encoding\n");
    serial_write("gmail   - Send Gmail test message\n");
    serial_write("gmailimage - Email the stored JPEG image\n");
    serial_write("-----------------------------\n");
}

/* ---------------------------------------------------
 * Function: show_status
 * --------------------------------------------------- */
static void show_status(void)
{
    char ip_address[16];
    char diagnostic_message[80];

    int event_count;
    int connect_status;

    serial_write("\nSystem Status:\n");
    serial_write("UART: Ready\n");

    if (wifi_manager_is_connected()) {

        serial_write("Wi-Fi: Connected\n");

    } else {

        serial_write("Wi-Fi: Disconnected / Connecting\n");
    }

    if (wifi_manager_has_ip()) {

        if (wifi_manager_get_ip(
                ip_address,
                sizeof(ip_address)) == 0) {

            serial_write("IP Address: ");
            serial_write(ip_address);
            serial_write("\n");
        }

    } else {

        serial_write("IP Address: Not assigned yet\n");
    }
    event_count = wifi_manager_get_connect_event_count();

    connect_status = wifi_manager_get_last_connect_status();

    snprintf(
        diagnostic_message,
        sizeof(diagnostic_message),
        "Wi-Fi Connect Events: %d\n",
        event_count
    );

    serial_write(diagnostic_message);

    snprintf(
        diagnostic_message,
        sizeof(diagnostic_message),
        "Last Connect Status: %d\n",
        connect_status
    );

    serial_write(diagnostic_message);

    snprintf(
    diagnostic_message,
    sizeof(diagnostic_message),
    "Driver Wi-Fi State: %d\n",
    wifi_manager_get_driver_state()
    );
    serial_write(diagnostic_message);

    serial_write("Interface Carrier: ");
    serial_write(
        wifi_manager_carrier_on() ? "ON\n" : "OFF\n"
    );

    serial_write("IPv4 Address Present: ");
    serial_write(
        wifi_manager_has_ipv4_address() ? "YES\n" : "NO\n"
    );

        
    snprintf(
        diagnostic_message,
        sizeof(diagnostic_message),
        "All Network Events: %d\n",
        wifi_manager_get_all_event_count()
    );
    serial_write(diagnostic_message);

    snprintf(
        diagnostic_message,
        sizeof(diagnostic_message),
        "Mismatched Interface Events: %d\n",
        wifi_manager_get_mismatched_event_count()
    );
    serial_write(diagnostic_message);

    snprintf(
        diagnostic_message,
        sizeof(diagnostic_message),
        "Driver SSID Length: %d\n",
        wifi_manager_get_driver_ssid_length()
    );
    serial_write(diagnostic_message);


    serial_write("HTTPS: Not configured yet\n");
    serial_write("JPEG: Not loaded yet\n");
}



/* ---------------------------------------------------
 * Function: request_wifi_connection
 *
 * Request Wi-Fi connection only once.
 * Can be called automatically or from UART.
 * --------------------------------------------------- */
static void request_wifi_connection(void)
{
    int wifi_result;
    char result_message[80];

    if (wifi_request_sent) {
        serial_write("\nWi-Fi request already sent.\n");
        serial_write("Use status to check the result.\n");
        return;
    }

    wifi_request_sent = true;

    serial_write("\nRequesting Wi-Fi connection...\n");

    wifi_result = wifi_manager_start();

    snprintf(
        result_message,
        sizeof(result_message),
        "Wi-Fi Request Return Code: %d\n",
        wifi_result
    );

    serial_write(result_message);

    if (wifi_result == 0) {

        serial_write("Wi-Fi connection requested.\n");

    } else {

        serial_write("ERROR: Wi-Fi request failed.\n");
    }
}


/* ---------------------------------------------------
 * Function: test_dns
 *
 * Resolve example.com using Zephyr's DNS resolver.
 * --------------------------------------------------- */
static void test_dns(void)
{
    struct zsock_addrinfo hints = {0};
    struct zsock_addrinfo *results = NULL;
    struct net_sockaddr_in *ipv4_address;

    char ip_address[16];

    int result;

    if (!wifi_manager_has_ip()) {
        serial_write("\nERROR: Wi-Fi has no IP address.\n");
        return;
    }

    serial_write("\nResolving example.com...\n");

    /* Request an IPv4 address for a TCP connection. */
    hints.ai_family = NET_AF_INET;
    hints.ai_socktype = NET_SOCK_STREAM;

    result = zsock_getaddrinfo(
        "example.com",
        "443",
        &hints,
        &results
    );

    if (result != 0 || results == NULL) {
        serial_write("ERROR: DNS resolution failed.\n");

        if (results != NULL) {
            zsock_freeaddrinfo(results);
        }

        return;
    }

    /* Read the first returned IPv4 address. */
    ipv4_address =
        (struct net_sockaddr_in *)results->ai_addr;

    if (net_addr_ntop(
            NET_AF_INET,
            &ipv4_address->sin_addr,
            ip_address,
            sizeof(ip_address)) != NULL) {

        serial_write("DNS resolved successfully.\n");
        serial_write("IP Address: ");
        serial_write(ip_address);
        serial_write("\n");

    } else {
        serial_write("ERROR: Address conversion failed.\n");
    }

    /* Release memory allocated by the DNS lookup. */
    zsock_freeaddrinfo(results);
}


/* ---------------------------------------------------
 * Function: process_command
 *
 * Process a completed command.
 * --------------------------------------------------- */
static void process_command(void)
{
    input_buffer[input_length] = '\0';

    if (strcmp(input_buffer, "help") == 0) {

        show_menu();

    } else if (strcmp(input_buffer, "status") == 0) {

        show_status();

    } else if (strcmp(input_buffer, "connect") == 0) {

        request_wifi_connection();

    } else if (strcmp(input_buffer, "ping") == 0) {

        serial_write("\nPONG\n");

    } else if (input_length == 0) {

        /* Empty command: no action required. */

    } else if (strcmp(input_buffer, "dns") == 0) {

        test_dns();

    } else if (strcmp(input_buffer, "https") == 0) {

        if (!wifi_manager_has_ip()) {

            serial_write("\nERROR: Wi-Fi not ready.\n");

        } else if (!time_sync_is_ready()) {

            serial_write(
                "\nERROR: System clock not synchronized.\n"
            );

            serial_write(
                "Run the time command before HTTPS.\n"
            );

        } else {

            int https_result;

            https_result = https_client_test(serial_write);

            if (https_result == 0) {

                serial_write("\nHTTPS test passed.\n");

            } else {

                serial_write("\nHTTPS test failed.\n");
            }
        }

    } else if (strcmp(input_buffer, "time") == 0) {

        if (!wifi_manager_has_ip()) {

            serial_write("\nERROR: Wi-Fi not ready.\n");

        } else {

            time_sync_now(serial_write);
        }        

    } else if (strcmp(input_buffer, "image") == 0) {

        char message[80];

        snprintf(
            message,
            sizeof(message),
            "\nStored JPEG size: %u bytes\n",
            (unsigned int)stored_jpeg_size
        );

        serial_write(message);

        if (image_data_is_jpeg()) {
            serial_write("JPEG markers: VALID\n");
        } else {
            serial_write("JPEG markers: INVALID\n");
        }        

    } else if (strcmp(input_buffer, "base64") == 0) {

        struct base64_test_stats stats = {0};

        char message[100];

        int result;

        serial_write("\nBase64 JPEG Encoding Test\n");

        if (!image_data_is_jpeg()) {

            serial_write("ERROR: Invalid JPEG markers.\n");

        } else if (!image_base64_selftest()) {

            serial_write("ERROR: Base64 self-test failed.\n");

        } else {

            serial_write("Base64 self-test: PASSED\n");

            result = image_base64_stream(
                base64_test_output,
                &stats
            );

            snprintf(
                message,
                sizeof(message),
                "Original JPEG: %u bytes\n",
                (unsigned int)stored_jpeg_size
            );
            serial_write(message);

            snprintf(
                message,
                sizeof(message),
                "Expected Base64: %u bytes\n",
                (unsigned int)image_base64_encoded_size()
            );
            serial_write(message);

            snprintf(
                message,
                sizeof(message),
                "Generated Base64: %u bytes\n",
                (unsigned int)stats.total_bytes
            );
            serial_write(message);

            snprintf(
                message,
                sizeof(message),
                "Output blocks: %u\n",
                (unsigned int)stats.blocks
            );
            serial_write(message);

            serial_write("First 12 characters: ");
            serial_write(stats.first);
            serial_write("\n");

            serial_write("Last 12 characters: ");
            serial_write(stats.last);
            serial_write("\n");

            if (result == 0 &&
                stats.total_bytes ==
                    image_base64_encoded_size()) {

                serial_write("Base64 encoding: PASSED\n");

            } else {

                serial_write("Base64 encoding: FAILED\n");
            }
        }

    } else if (strcmp(input_buffer, "gmail") == 0) {

        if (!wifi_manager_has_ip()) {

            serial_write("\nERROR: Wi-Fi not ready.\n");

        } else if (!time_sync_is_ready()) {

            serial_write("\nERROR: Run time first.\n");

        } else {

            int gmail_result = gmail_send_test(serial_write);

            if (gmail_result == 1) {

                serial_write(
                    "\nGmail request received a redirect.\n"
                    "Check your inbox before retrying.\n"
                );

            } else {

                serial_write("\nGmail request did not complete normally.\n");
            }
        }
    
    } else if (strcmp(input_buffer, "gmailimage") == 0) {

        if (!wifi_manager_has_ip()) {

            serial_write("\nERROR: Wi-Fi not ready.\n");

        } else if (!time_sync_is_ready()) {

            serial_write("\nERROR: Run time first.\n");

        } else {

            int gmail_result;

            gmail_result = gmail_send_image(serial_write);

            if (gmail_result == 1) {

                serial_write(
                    "\nImage request received a Google redirect.\n"
                    "Check Gmail for the JPEG attachment.\n"
                );

            } else {

                serial_write(
                    "\nImage request did not complete normally.\n"
                );
            }
        }

    } else {

        serial_write("\nUnknown command.\n");
        serial_write("Type help for available commands.\n");
    }

    input_length = 0;
}

/* ---------------------------------------------------
 * Function: handle_character
 *
 * Handle:
 * 1. Normal characters
 * 2. Backspace
 * 3. Enter
 * --------------------------------------------------- */
static void handle_character(unsigned char character)
{
    /* Backspace or Delete */
    if (character == '\b' || character == 127) {

        if (input_length > 0) {

            input_length--;

            /* Erase one character on terminal. */
            serial_write_char('\b');
            serial_write_char(' ');
            serial_write_char('\b');
        }

        return;
    }

    /* Enter */
    if (character == '\r' || character == '\n') {

        serial_write("\n");

        process_command();

        serial_write("\nESP32S3> ");

        return;
    }

    /* Accept normal printable ASCII characters. */
    if (character >= 32 && character <= 126) {

        if (input_length < (INPUT_BUFFER_SIZE - 1)) {

            input_buffer[input_length] = (char)character;

            input_length++;

            /* Echo the received character. */
            serial_write_char((char)character);

        } else {

            serial_write("\nERROR: Input too long.\n");

            input_length = 0;

            serial_write("ESP32S3> ");
        }
    }
}

/* ---------------------------------------------------
 * Function: main
 * --------------------------------------------------- */
int main(void)
{
    unsigned char received_character;

    int result;

    bool previous_was_cr = false;

    int64_t wifi_auto_start_time_ms;

    bool automatic_time_attempted = false;

    /* Verify that UART is initialized. */
    if (!device_is_ready(uart_device)) {
        return 0;
    }

    serial_write("\n");
    serial_write("====================================\n");
    serial_write("ESP32-S3 Wi-Fi Image Email System\n");
    serial_write("====================================\n");

    serial_write("UART initialized successfully.\n");
    serial_write("Backspace support enabled.\n");

    // serial_write("\nStarting Wi-Fi automatically...\n");

    // k_msleep(5000);

    // int wifi_result = wifi_manager_start();
    // char result_message[80];
    serial_write("\nAutomatic Wi-Fi connection enabled.\n");
    serial_write("Connection scheduled after 30 seconds.\n");
    serial_write("Type connect to start it earlier.\n");

    wifi_auto_start_time_ms =
        k_uptime_get() + AUTO_WIFI_DELAY_MS;

    // snprintf(
    //     result_message,
    //     sizeof(result_message),
    //     "Wi-Fi Request Return Code: %d\n",
    //     wifi_result
    // );

    // serial_write(result_message);

    // if (wifi_result == 0) {

    //     serial_write("Wi-Fi connection requested.\n");
    //     serial_write("Use 'status' to check connection.\n");

    // } else {

    //     serial_write("ERROR: Wi-Fi connection request failed.\n");
    //     serial_write("Check Wi-Fi configuration and network settings.\n");
    // }    

    show_menu();

    serial_write("\nESP32S3> ");

    while (1) {

        
        /*
         * Automatically request Wi-Fi connection
         * after the startup delay.
         *
         * The UART interface remains responsive
         * during this waiting period.
         */
        if (!wifi_request_sent) {

            if (k_uptime_get() >=
                wifi_auto_start_time_ms) {

                serial_write(
                    "\n[Wi-Fi] Automatic startup\n"
                );

                request_wifi_connection();

                serial_write("\nESP32S3> ");
            }
        }

    /*
    * Automatically synchronize time once Wi-Fi
    * has obtained an IPv4 address.
    */
    if (!automatic_time_attempted &&
        wifi_manager_has_ip()) {

        automatic_time_attempted = true;

        serial_write("\n[Time] Automatic synchronization\n");

        int result = time_sync_now(serial_write);

        if (result == 0) {
            serial_write("[Time] System clock ready.\n");
        } else {
            serial_write("[Time] Automatic sync failed.\n");
            serial_write("Use the time command to retry.\n");
        }

        serial_write("\nESP32S3> ");
    }        

        result = uart_poll_in(
            uart_device,
            &received_character
        );

        if (result == 0) {

            /* Ignore LF after CR for CRLF terminals. */
            if (received_character == '\n' &&
                previous_was_cr) {

                previous_was_cr = false;
                continue;
            }

            previous_was_cr =
                (received_character == '\r');

            handle_character(received_character);

        } else {

            /* No character available. */
            k_msleep(10);
        }
    }

    return 0;
}
