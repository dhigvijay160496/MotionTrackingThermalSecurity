
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/net/socket.h>
#include <zephyr/multi_heap/shared_multi_heap.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

#include "camera_thread.h"
#include "gmail_client.h"
#include "https_client.h"
#include "image_base64.h"
#include "image_data.h"
#include "network_thread.h"
#include "pipeline_events.h"
#include "time_sync.h"
#include "wifi_manager.h"
#include "supervisor_thread.h"
#include "camera_probe.h"
// #include "camera_xclk.h"
#include "camera_capture.h"
#include "camera_jpeg.h"

#define INPUT_BUFFER_SIZE 64

/*
 * UART is shared by the main, network,
 * and later supervisor threads.
 */
static const struct device *const uart_device =
    DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

K_MUTEX_DEFINE(uart_output_mutex);

static char input_buffer[INPUT_BUFFER_SIZE];
static size_t input_length;

/*
 * Raw UART output.
 *
 * Call this only while holding
 * uart_output_mutex.
 */
static void serial_write_char_unlocked(char value)
{
    uart_poll_out(uart_device, value);
}

/*
 * Print one complete message without
 * mixing characters from other threads.
 */
static void serial_write(const char *message)
{
    k_mutex_lock(&uart_output_mutex, K_FOREVER);

    while (*message != '\0') {

        if (*message == '\n') {
            serial_write_char_unlocked('\r');
        }

        serial_write_char_unlocked(*message);
        message++;
    }

    k_mutex_unlock(&uart_output_mutex);
}

/*
 * Echo a single character typed
 * at the terminal.
 */
static void serial_write_char(char value)
{
    k_mutex_lock(&uart_output_mutex, K_FOREVER);

    serial_write_char_unlocked(value);

    k_mutex_unlock(&uart_output_mutex);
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
                 "  connect    Request Wi-Fi connection early/retry\n"
                 "  dns        Resolve example.com\n"
                 "  time       Request SNTP synchronization\n"
                 "  https      HTTPS GET test\n"
                 "  image      Verify stored JPEG\n"
                 "  base64     Verify Base64 stream\n"
                 "  gmail      Send plain test email\n"
                 "  gmailimage Send stored JPEG attachment\n"
                 "  gmailreal  Capture OV5640 + JPEG + send Gmail\n"
                 "  camid      Read OV5640 chip ID\n"
                 "  camdev     Check native camera devices\n"
                 "  camcapture Capture one real OV5640 frame\n");
}

/*
 * Display system status.
 *
 * Wi-Fi is now managed by network_thread.c.
 */
static void show_status(void)
{
    char address[16];
    char message[100];

    serial_write("\nSystem status:\n");

    if (wifi_manager_has_ip()) {

        serial_write("Wi-Fi: Connected with IPv4\n");

    } else if (wifi_manager_is_connected()) {

        serial_write("Wi-Fi: Associated, waiting for IPv4\n");

    } else if (!network_thread_has_requested()) {

        serial_write("Wi-Fi: Not started\n");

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

    serial_write(
        time_sync_is_ready() ?
        "UTC clock: Synchronized\n" :
        "UTC clock: Not synchronized\n"
    );

    snprintf(
        message,
        sizeof(message),
        "Stored JPEG: %u bytes (%s)\n",
        (unsigned int)stored_jpeg_size,
        image_data_is_jpeg() ?
            "markers valid" :
            "markers invalid"
    );

    serial_write(message);

    serial_write(
        gmail_client_is_configured() ?
        "Gmail relay: Configured (manual command)\n" :
        "Gmail relay: Configuration invalid\n"
    );

    serial_write(
        "HTTPS: Requires Wi-Fi and synchronized clock\n"
    );
}

/*
 * Test DNS resolution using the existing
 * Wi-Fi connection.
 */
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

    if (zsock_getaddrinfo(
            "example.com",
            "443",
            &hints,
            &addresses
        ) != 0 || addresses == NULL) {

        serial_write("\nDNS resolution failed.\n");

        if (addresses != NULL) {
            zsock_freeaddrinfo(addresses);
        }

        return;
    }

    ipv4 = (struct net_sockaddr_in *)addresses->ai_addr;

    if (net_addr_ntop(
            NET_AF_INET,
            &ipv4->sin_addr,
            address,
            sizeof(address)
        ) != NULL) {

        serial_write("\nexample.com IPv4: ");
        serial_write(address);
        serial_write("\n");

    } else {

        serial_write("\nDNS address conversion failed.\n");
    }

    zsock_freeaddrinfo(addresses);
}

/*
 * Store statistics while testing
 * the existing JPEG Base64 encoder.
 */
struct base64_stats {
    size_t bytes;
    size_t blocks;

    char first[13];
    char last[13];

    size_t first_length;
    size_t last_length;
};

static int collect_base64_stats(
    const char *data,
    size_t length,
    void *context)
{
    struct base64_stats *stats =
        (struct base64_stats *)context;

    size_t take;

    if (stats->first_length < 12U) {

        take = 12U - stats->first_length;

        if (take > length) {
            take = length;
        }

        memcpy(
            stats->first + stats->first_length,
            data,
            take
        );

        stats->first_length += take;

        stats->first[stats->first_length] = '\0';
    }

    if (length >= 12U) {

        memcpy(
            stats->last,
            data + length - 12U,
            12U
        );

        stats->last_length = 12U;

    } else {

        size_t keep = stats->last_length;

        if (keep > 12U - length) {
            keep = 12U - length;
        }

        memmove(
            stats->last,
            stats->last + stats->last_length - keep,
            keep
        );

        memcpy(
            stats->last + keep,
            data,
            length
        );

        stats->last_length = keep + length;
    }

    stats->last[stats->last_length] = '\0';

    stats->bytes += length;
    stats->blocks++;

    return 0;
}

/*
 * Verify the Base64 encoder without
 * transmitting the image.
 */
static void test_base64(void)
{
    struct base64_stats stats = {0};
    char message[128];
    int result;

    if (!image_data_is_jpeg() ||
        !image_base64_selftest()) {

        serial_write(
            "\nBase64 self-test or JPEG marker check FAILED.\n"
        );

        return;
    }

    result = image_base64_stream(
        collect_base64_stats,
        &stats
    );

    snprintf(
        message,
        sizeof(message),
        "\nJPEG: %u bytes | Base64: %u/%u bytes | blocks: %u\n",
        (unsigned int)stored_jpeg_size,
        (unsigned int)stats.bytes,
        (unsigned int)image_base64_encoded_size(),
        (unsigned int)stats.blocks
    );

    serial_write(message);

    serial_write("First 12: ");
    serial_write(stats.first);

    serial_write("\nLast 12: ");
    serial_write(stats.last);
    serial_write("\n");

    serial_write(
        result == 0 &&
        stats.bytes == image_base64_encoded_size() ?
        "Base64 verification: PASSED\n" :
        "Base64 verification: FAILED\n"
    );
}

/*
 * Process UART commands.
 *
 * Main no longer starts Wi-Fi or
 * synchronizes SNTP directly.
 *
 * Those operations are requested
 * through the network worker.
 */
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

        if (wifi_manager_has_ip()) {

            serial_write(
                "\nWi-Fi is already connected.\n"
            );

        } else {

            network_thread_request_connect();

            serial_write(
                "\nWi-Fi connect/retry request queued.\n"
            );
        }

    } else if (strcmp(input_buffer, "dns") == 0) {

        test_dns();

    } else if (strcmp(input_buffer, "image") == 0) {

        snprintf(
            message,
            sizeof(message),
            "\nStored JPEG: %u bytes, markers: %s\n",
            (unsigned int)stored_jpeg_size,
            image_data_is_jpeg() ? "VALID" : "INVALID"
        );

        serial_write(message);

    } else if (strcmp(input_buffer, "base64") == 0) {

        test_base64();

    } else if (strcmp(input_buffer, "time") == 0) {

        if (!wifi_manager_has_ip()) {

            serial_write(
                "\nERROR: Wi-Fi not ready.\n"
            );

        } else {

            network_thread_request_time_sync();

            serial_write(
                "\nSNTP synchronization request queued.\n"
            );
        }

  } else if (strcmp(input_buffer, "gmailimage") == 0) {

        /*
         * Image email is now performed by
         * the supervisor thread.
         */
        result = supervisor_thread_request_image_email();

        if (result == 0) {

            serial_write(
                "\n[Main] Image email request queued.\n"
            );

        } else if (result == -EAGAIN) {

            serial_write(
                "\nERROR: Pipeline or network not ready.\n"
            );

        } else if (result == -EBUSY) {

            serial_write(
                "\nERROR: Image email already pending.\n"
            );

        } else {

            serial_write(
                "\nERROR: Could not queue image email.\n"
            );
        }

    } else if (strcmp(input_buffer, "https") == 0 ||
               strcmp(input_buffer, "gmail") == 0) {

        /*
         * Avoid running another TLS operation
         * while the supervisor is sending
         * the JPEG attachment.
         */
        if (supervisor_thread_image_email_busy()) {

            serial_write(
                "\nERROR: Image email transmission is busy.\n"
            );

            return;
        }

        if (!wifi_manager_has_ip() ||
            !time_sync_is_ready()) {

            serial_write(
                "\nERROR: Wi-Fi and synchronized clock required.\n"
            );

            return;
        }

        if (strcmp(input_buffer, "https") == 0) {

            result = https_client_test(serial_write);

            serial_write(
                result == 0 ?
                "HTTPS test: PASSED\n" :
                "HTTPS test: FAILED\n"
            );

        } else {

            result = gmail_send_test(serial_write);

            if (result == GMAIL_RESULT_REDIRECT) {

                serial_write(
                    "Google returned a redirect. "
                    "Check inbox before retrying.\n"
                );

            } else if (result == 0) {

                serial_write(
                    "Gmail request completed; "
                    "confirm delivery in inbox.\n"
                );

            } else {

                snprintf(
                    message,
                    sizeof(message),
                    "Gmail request failed: %d\n",
                    result
                );

                serial_write(message);
            }
        }
    
    } else if (strcmp(input_buffer, "gmailreal") == 0) {

        /* A manual command: capture first, then encode, then POST. */
        if (supervisor_thread_image_email_busy()) {
            serial_write("\n[RealEmail] Other image email is busy.\n");
            return;
        }
        if (!wifi_manager_has_ip() || !time_sync_is_ready()) {
            serial_write("\n[RealEmail] Wi-Fi and SNTP time required.\n");
            return;
        }
        if (!gmail_client_is_configured()) {
            serial_write("\n[RealEmail] Gmail configuration invalid.\n");
            return;
        }

        const uint8_t *raw_frame = NULL;
        size_t raw_length = 0;
        uint8_t *jpeg_workspace = NULL;
        size_t jpeg_capacity = 0;
        const uint8_t *jpeg_image = NULL;
        size_t jpeg_length = 0;

        serial_write("\n[RealEmail] Capturing OV5640 photograph...\n");
        camera_capture_enable_uart_dump(false);
        result = camera_capture_once(serial_write);
        if (result != 0) {
            snprintf(message, sizeof(message),
                     "[RealEmail] Camera capture failed: %d\n", result);
            serial_write(message);
            return;
        }
        result = camera_capture_get_last_rgb565(&raw_frame, &raw_length);
        if (result != 0) {
            serial_write("[RealEmail] Second DMA frame unavailable.\n");
            return;
        }
        result = camera_capture_get_jpeg_workspace(&jpeg_workspace, &jpeg_capacity);
        if (result != 0) {
            serial_write("[RealEmail] No JPEG output workspace available.\n");
            return;
        }
        result = camera_jpeg_encode_rgb565(raw_frame, raw_length,
                                          jpeg_workspace, jpeg_capacity,
                                          &jpeg_length);
        if (result != 0) {
            snprintf(message, sizeof(message),
                     "[RealEmail] JPEG encoding failed: %d (capacity %u bytes)\n",
                     result, (unsigned int)jpeg_capacity);
            serial_write(message);
            return;
        }
        jpeg_image = jpeg_workspace;
        snprintf(message, sizeof(message),
                 "[RealEmail] Actual JPEG encoded: %u bytes (DMA workspace: %u)\n",
                 (unsigned int)jpeg_length, (unsigned int)jpeg_capacity);
        serial_write(message);
        serial_write("[RealEmail] Starting HTTPS Gmail upload...\n");

        result = gmail_send_camera_image(serial_write,
                                         jpeg_image, jpeg_length);
        if (result == GMAIL_RESULT_REDIRECT) {
            serial_write("[RealEmail] Google acknowledged via redirect. "
                         "Check inbox and attachment before retrying.\n");
        } else if (result == 0) {
            serial_write("[RealEmail] Request completed. Verify inbox.\n");
        } else {
            snprintf(message, sizeof(message),
                     "[RealEmail] Gmail upload failed: %d\n", result);
            serial_write(message);
        }

    } else if (strcmp(input_buffer, "camid") == 0) {

        camera_probe_id(serial_write);        

    } else if (strcmp(input_buffer, "camdev") == 0) {

        camera_probe_video(serial_write);

    } else if (strcmp(input_buffer, "camcapture") == 0) {

        camera_capture_enable_uart_dump(true);
        serial_write(
            "[Capture] UART RGB565 export enabled.\n"
        );
        camera_capture_once(serial_write);        

    } else {

        serial_write(
            "\nUnknown command. Type help.\n"
        );
    }
}

/*
 * Handle received UART characters.
 */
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

            serial_write(
                "\nERROR: Command too long.\n"
            );

            print_prompt();
        }
    }
}

/*
 * Main application.
 *
 * Camera and network activities are
 * handled by separate Zephyr threads.
 *
 * Main temporarily acts as the supervisor
 * and handles UART interaction.
 */
int main(void)
{
    unsigned char received_character;

    bool previous_was_cr = false;


    if (!device_is_ready(uart_device)) {
        return 0;
    }

    serial_write(
        "\n====================================\n"
        "ESP32-S3 Wi-Fi Image Email System\n"
        "====================================\n"
    );

    serial_write(
        "Camera: independent worker thread\n"
        "Wi-Fi: network worker after 5 seconds\n"
        "Clock: SNTP managed by network worker\n"
        "Email: manual command only\n"
    );

    show_menu();


    /*
    * Project 19: Two VGA RGB565 frame buffers.
    *
    * Each buffer:
    * 640 x 480 x 2 = 614400 bytes.
    *
    * This tests PSRAM only, not camera DMA.
    */
    {
        const size_t frame_size = 640U * 480U * 2U;

        serial_write("\n[PSRAM] Testing two VGA buffers...\n");

        uint8_t *frame0 = shared_multi_heap_aligned_alloc(
            SMH_REG_ATTR_EXTERNAL,
            64,
            frame_size
        );

        uint8_t *frame1 = shared_multi_heap_aligned_alloc(
            SMH_REG_ATTR_EXTERNAL,
            64,
            frame_size
        );

        if (frame0 == NULL || frame1 == NULL) {

            serial_write("[PSRAM] Dual allocation FAILED.\n");

        } else {

            bool passed = true;

            serial_write("[PSRAM] Both allocations successful.\n");

            /*
            * Write different patterns to the
            * two buffers.
            */
            for (size_t i = 0; i < frame_size; i++) {

                uint8_t pattern =
                    (uint8_t)((i ^ (i >> 8)) & 0xFFU);

                frame0[i] = pattern;
                frame1[i] = (uint8_t)(pattern ^ 0xFFU);
            }

            /*
            * Verify both buffers independently.
            */
            for (size_t i = 0; i < frame_size; i++) {

                uint8_t expected =
                    (uint8_t)((i ^ (i >> 8)) & 0xFFU);

                if (frame0[i] != expected ||
                    frame1[i] != (uint8_t)(expected ^ 0xFFU)) {

                    passed = false;
                    break;
                }
            }

            if (passed) {

                serial_write(
                    "[PSRAM] Two VGA buffers PASSED.\n"
                );

            } else {

                serial_write(
                    "[PSRAM] Buffer verification FAILED.\n"
                );
            }
        }

        if (frame0 != NULL) {
            shared_multi_heap_free(frame0);
        }

        if (frame1 != NULL) {
            shared_multi_heap_free(frame1);
        }

        serial_write("[PSRAM] Test finished.\n");
    }


    /*
     * Request the simulated camera capture.
     *
     * Camera work now executes independently.
     */
    serial_write(
        "\n[Camera] Starting simulated JPEG capture.\n"
    );

    /*
    * Start OV5640 external clock before
    * attempting to communicate over I2C.
    */
    // int xclk_result;

    // xclk_result = camera_xclk_start(serial_write);

    // if (xclk_result != 0) {
    //     serial_write("[Camera] ERROR: XCLK did not start.\n");
    // } else {
    //     serial_write("[Camera] XCLK initialization succeeded.\n");
    // }   

    camera_thread_start_capture();

    /*
     * Start the network thread.
     *
     * It handles:
     * - Wi-Fi connection
     * - DHCP readiness
     * - Connection retries
     * - SNTP synchronization
     * - EVENT_NETWORK_READY
     */
    network_thread_start(serial_write);

    supervisor_thread_start(serial_write);

    print_prompt();

    while (1) {

        /*
         * Process UART input.
         *
         * Camera and network work continue
         * independently while main polls UART.
         */
        if (uart_poll_in(
                uart_device,
                &received_character
            ) == 0) {

            if (received_character == '\n' &&
                previous_was_cr) {

                previous_was_cr = false;

                continue;
            }

            previous_was_cr =
                (received_character == '\r');

            handle_character(received_character);

        } else {

            k_msleep(10);
        }
    }

    return 0;
}
