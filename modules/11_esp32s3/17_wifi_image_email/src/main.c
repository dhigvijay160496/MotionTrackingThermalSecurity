#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/net/socket.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gmail_client.h"
#include "https_client.h"
#include "image_base64.h"
#include "image_data.h"
#include "time_sync.h"
#include "wifi_manager.h"

#define INPUT_BUFFER_SIZE 64
#define WIFI_START_DELAY_MS 5000
#define WIFI_RETRY_DELAY_MS 5000
#define WIFI_CONNECT_TIMEOUT_MS 20000

static const struct device *const uart_device =
    DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static char input_buffer[INPUT_BUFFER_SIZE];
static size_t input_length;
static bool wifi_request_sent;
static int64_t wifi_request_time_ms = -1;

static void serial_write_char(char value)
{
    uart_poll_out(uart_device, value);
}

/* This UART output is independent of the Zephyr shell and console backend. */
static void serial_write(const char *message)
{
    while (*message != '\0') {
        if (*message == '\n') {
            serial_write_char('\r');
        }
        serial_write_char(*message);
        ++message;
    }
}

static void print_prompt(void)
{
    serial_write("\nESP32S3> ");
}

static void show_menu(void)
{
    serial_write("\nCommands:\n"
                 "  help       Show commands\n"
                 "  status     Wi-Fi, clock and JPEG status\n"
                 "  ping       UART response test\n"
                 "  connect    Request Wi-Fi connection early\n"
                 "  dns        Resolve example.com\n"
                 "  time       Synchronize UTC clock\n"
                 "  https      HTTPS GET test\n"
                 "  image      Verify stored JPEG\n"
                 "  base64     Verify Base64 stream\n"
                 "  gmail      Send plain test email\n"
                 "  gmailimage Send stored JPEG attachment\n");
}

static void show_status(void)
{
    char address[16];
    char message[100];

    serial_write("\nSystem status:\n");
    if (!wifi_request_sent) {
        serial_write("Wi-Fi: Not started\n");
    } else if (wifi_manager_has_ip()) {
        serial_write("Wi-Fi: Connected with IPv4\n");
    } else if (wifi_manager_is_connected()) {
        serial_write("Wi-Fi: Associated, waiting for IPv4\n");
    } else {
        serial_write("Wi-Fi: Connecting or disconnected\n");
    }

    if (wifi_manager_get_ip(address, sizeof(address)) == 0) {
        serial_write("IPv4: ");
        serial_write(address);
        serial_write("\n");
    } else {
        serial_write("IPv4: Not assigned\n");
    }

    serial_write(time_sync_is_ready() ?
                 "UTC clock: Synchronized\n" :
                 "UTC clock: Not synchronized\n");
    snprintf(message, sizeof(message), "Stored JPEG: %u bytes (%s)\n",
             (unsigned int)stored_jpeg_size,
             image_data_is_jpeg() ? "markers valid" : "markers invalid");
    serial_write(message);
    serial_write(gmail_client_is_configured() ?
                 "Gmail relay: Configured (manual command)\n" :
                 "Gmail relay: Configuration invalid\n");
    serial_write("HTTPS: Requires Wi-Fi and synchronized clock\n");
}

static int request_wifi_connection(void)
{
    char message[80];
    int result;

    if (wifi_request_sent) {
        serial_write("\nWi-Fi request already submitted.\n");
        return 0;
    }
    serial_write("\nRequesting Wi-Fi connection...\n");
    wifi_request_time_ms = k_uptime_get();
    if (result != 0) {
        wifi_request_time_ms = -1;
    }
    result = wifi_manager_start();
    snprintf(message, sizeof(message), "Wi-Fi request result: %d\n", result);
    serial_write(message);
    if (result == 0) {
        wifi_request_sent = true;
        serial_write("Waiting for connection and DHCP...\n");
    }
    return result;
}

static void test_dns(void)
{
    struct zsock_addrinfo hints = {0};
    struct zsock_addrinfo *addresses = NULL;
    struct net_sockaddr_in *ipv4;
    char address[16];

    if (!wifi_manager_has_ip()) {
        serial_write("\nERROR: Wi-Fi not ready.\n");
        return;
    }

    hints.ai_family = NET_AF_INET;
    hints.ai_socktype = NET_SOCK_STREAM;
    if (zsock_getaddrinfo("example.com", "443", &hints, &addresses) != 0 ||
        addresses == NULL) {
        serial_write("\nDNS resolution failed.\n");
        if (addresses != NULL) {
            zsock_freeaddrinfo(addresses);
        }
        return;
    }

    ipv4 = (struct net_sockaddr_in *)addresses->ai_addr;
    if (net_addr_ntop(NET_AF_INET, &ipv4->sin_addr,
                      address, sizeof(address)) != NULL) {
        serial_write("\nexample.com IPv4: ");
        serial_write(address);
        serial_write("\n");
    } else {
        serial_write("\nDNS address conversion failed.\n");
    }
    zsock_freeaddrinfo(addresses);
}

struct base64_stats {
    size_t bytes;
    size_t blocks;
    char first[13];
    char last[13];
    size_t first_length;
    size_t last_length;
};

static int collect_base64_stats(const char *data, size_t length, void *context)
{
    struct base64_stats *stats = (struct base64_stats *)context;
    size_t take;

    if (stats->first_length < 12U) {
        take = 12U - stats->first_length;
        if (take > length) {
            take = length;
        }
        memcpy(stats->first + stats->first_length, data, take);
        stats->first_length += take;
        stats->first[stats->first_length] = '\0';
    }

    if (length >= 12U) {
        memcpy(stats->last, data + length - 12U, 12U);
        stats->last_length = 12U;
    } else {
        size_t keep = stats->last_length;
        if (keep > 12U - length) {
            keep = 12U - length;
        }
        memmove(stats->last, stats->last + stats->last_length - keep, keep);
        memcpy(stats->last + keep, data, length);
        stats->last_length = keep + length;
    }
    stats->last[stats->last_length] = '\0';
    stats->bytes += length;
    stats->blocks++;
    return 0;
}

static void test_base64(void)
{
    struct base64_stats stats = {0};
    char message[128];
    int result;

    if (!image_data_is_jpeg() || !image_base64_selftest()) {
        serial_write("\nBase64 self-test or JPEG marker check FAILED.\n");
        return;
    }

    result = image_base64_stream(collect_base64_stats, &stats);
    snprintf(message, sizeof(message),
             "\nJPEG: %u bytes | Base64: %u/%u bytes | blocks: %u\n",
             (unsigned int)stored_jpeg_size,
             (unsigned int)stats.bytes,
             (unsigned int)image_base64_encoded_size(),
             (unsigned int)stats.blocks);
    serial_write(message);
    serial_write("First 12: ");
    serial_write(stats.first);
    serial_write("\nLast 12: ");
    serial_write(stats.last);
    serial_write("\n");
    serial_write(result == 0 && stats.bytes == image_base64_encoded_size() ?
                 "Base64 verification: PASSED\n" :
                 "Base64 verification: FAILED\n");
}

static void process_command(void)
{
    int result;
    char message[80];
    input_buffer[input_length] = '\0';

    if (input_length == 0U) {
        return;
    }
    if (strcmp(input_buffer, "help") == 0) {
        show_menu();
    } else if (strcmp(input_buffer, "status") == 0) {
        show_status();
    } else if (strcmp(input_buffer, "ping") == 0) {
        serial_write("\nPONG\n");
    } else if (strcmp(input_buffer, "connect") == 0) {
        request_wifi_connection();
    } else if (strcmp(input_buffer, "dns") == 0) {
        test_dns();
    } else if (strcmp(input_buffer, "image") == 0) {
        snprintf(message, sizeof(message), "\nStored JPEG: %u bytes, markers: %s\n",
                 (unsigned int)stored_jpeg_size,
                 image_data_is_jpeg() ? "VALID" : "INVALID");
        serial_write(message);
    } else if (strcmp(input_buffer, "base64") == 0) {
        test_base64();
    } else if (strcmp(input_buffer, "time") == 0) {
        if (!wifi_manager_has_ip()) {
            serial_write("\nERROR: Wi-Fi not ready.\n");
        } else {
            time_sync_now(serial_write);
        }
    } else if (strcmp(input_buffer, "https") == 0 ||
               strcmp(input_buffer, "gmail") == 0 ||
               strcmp(input_buffer, "gmailimage") == 0) {
        if (!wifi_manager_has_ip() || !time_sync_is_ready()) {
            serial_write("\nERROR: Wi-Fi and synchronized clock required.\n");
            return;
        }

        if (strcmp(input_buffer, "https") == 0) {
            result = https_client_test(serial_write);
            serial_write(result == 0 ? "HTTPS test: PASSED\n" :
                                       "HTTPS test: FAILED\n");
        } else {
            result = (strcmp(input_buffer, "gmail") == 0) ?
                     gmail_send_test(serial_write) :
                     gmail_send_image(serial_write);
            if (result == GMAIL_RESULT_REDIRECT) {
                serial_write("Google returned a redirect. Check inbox before retrying.\n");
            } else {
                snprintf(message, sizeof(message),
                         "Gmail request failed: %d\n", result);
                serial_write(message);
            }
        }
    } else {
        serial_write("\nUnknown command. Type help.\n");
    }
}

static void handle_character(unsigned char character)
{
    if (character == '\b' || character == 127) {
        if (input_length > 0U) {
            input_length--;
            serial_write("\b \b");
        }
        return;
    }

    if (character == '\r' || character == '\n') {
        serial_write("\n");
        process_command();
        input_length = 0U;
        print_prompt();
        return;
    }

    if (character >= 32U && character <= 126U) {
        if (input_length < INPUT_BUFFER_SIZE - 1U) {
            input_buffer[input_length++] = (char)character;
            serial_write_char((char)character);
        } else {
            input_length = 0U;
            serial_write("\nERROR: Command too long.\n");
            print_prompt();
        }
    }
}

int main(void)
{
    unsigned char received_character;
    bool previous_was_cr = false;
    bool automatic_time_attempted = false;
    int64_t next_wifi_attempt_ms;
    bool wifi_timing_reported = false;

    if (!device_is_ready(uart_device)) {
        return 0;
    }

    serial_write("\n====================================\n"
                 "ESP32-S3 Wi-Fi Image Email System\n"
                 "====================================\n");
    serial_write("Wi-Fi: automatic after 3 seconds\n"
                 "Clock: SNTP after DHCP\n"
                 "Email: manual command only\n");
    show_menu();
    print_prompt();

    next_wifi_attempt_ms = k_uptime_get() + WIFI_START_DELAY_MS;

    while (1) {
        if (!wifi_request_sent && k_uptime_get() >= next_wifi_attempt_ms) {
            int result;
            serial_write("\n[Wi-Fi] Automatic startup\n");
            result = request_wifi_connection();
            if (result != 0) {
                /* Retry the request, but never spin on initialization failure. */
                next_wifi_attempt_ms = k_uptime_get() + WIFI_RETRY_DELAY_MS;
            }
            print_prompt();
        }
        /*
        * Measure how long Wi-Fi and DHCP took.
        * Print the result only once.
        */
        if (!wifi_timing_reported &&
            wifi_request_sent &&
            wifi_manager_has_ip()) {

            char message[128];

            int64_t ready_time_ms = k_uptime_get();

            int64_t connection_time_ms =
                ready_time_ms - wifi_request_time_ms;

            wifi_timing_reported = true;

            snprintf(
                message,
                sizeof(message),
                "\n[Timing] IPv4 ready at %lld ms from boot\n",
                (long long)ready_time_ms
            );

            serial_write(message);

            snprintf(
                message,
                sizeof(message),
                "[Timing] Wi-Fi + DHCP took %lld ms\n",
                (long long)connection_time_ms
            );

            serial_write(message);
        }

        /*
        * Retry when:
        * 1. The Wi-Fi driver reports failure or disconnection.
        * 2. No IPv4 address arrives within 20 seconds.
        *
        * The timeout also covers a stalled DHCP process.
        */
        if (wifi_request_sent && !wifi_manager_has_ip()) {
            struct wifi_event_debug debug;
            wifi_manager_get_last_event_debug(&debug);
            bool failed = wifi_manager_connection_failed();

            bool timed_out =
                wifi_request_time_ms >= 0 &&
                (k_uptime_get() - wifi_request_time_ms) >=
                    WIFI_CONNECT_TIMEOUT_MS;

            if (failed || timed_out) {

                char debug_message[160];

                snprintf(
                    debug_message,
                    sizeof(debug_message),
                    "[Wi-Fi] Event=%d Status=%d IEEE status=%d Reason=%d\n",
                    debug.event_type,
                    debug.status,
                    debug.status_code,
                    debug.reason_code
                );

                serial_write(debug_message);                

                if (timed_out && !failed) {
                    serial_write(
                        "\n[Wi-Fi] Connection/DHCP timeout.\n"
                    );

                    /* Reset the stalled attempt. */
                    wifi_manager_disconnect();

                } else {
                    serial_write(
                        "\n[Wi-Fi] Connection failed or disconnected.\n"
                    );
                }

                wifi_request_sent = false;
                wifi_request_time_ms = -1;
                wifi_timing_reported = false;

                next_wifi_attempt_ms =
                    k_uptime_get() + WIFI_RETRY_DELAY_MS;

                serial_write(
                    "[Wi-Fi] Retrying in 5 seconds.\n"
                );

                print_prompt();
            }
        }        

        if (!automatic_time_attempted && wifi_manager_has_ip()) {
            int result;
            automatic_time_attempted = true;
            serial_write("\n[Time] Automatic synchronization\n");
            result = time_sync_now(serial_write);
            serial_write(result == 0 ? "[Time] System clock ready.\n" :
                                        "[Time] Sync failed; type time to retry.\n");
            print_prompt();
        }

        if (uart_poll_in(uart_device, &received_character) == 0) {
            if (received_character == '\n' && previous_was_cr) {
                previous_was_cr = false;
                continue;
            }
            previous_was_cr = (received_character == '\r');
            handle_character(received_character);
        } else {
            k_msleep(10);
        }
    }

    return 0;
}
