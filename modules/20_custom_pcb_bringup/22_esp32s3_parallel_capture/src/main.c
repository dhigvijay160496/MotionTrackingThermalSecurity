#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/net/socket.h>

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "camera_capture.h"
#include "camera_jpeg.h"
#include "camera_probe.h"
#include "capture_thread.h"
#include "pipeline_events.h"
#include "gmail_client.h"
#include "https_client.h"
#include "image_base64.h"
#include "image_data.h"
#include "network_thread.h"
#include "supervisor_thread.h"
#include "time_sync.h"
#include "wifi_manager.h"
#include "diagnostic_led.h"

#define INPUT_BUFFER_SIZE 64

/* GPIO38 and GPIO39 are port 1, local pins 6 and 7. */
#define TRIGGER_PIN 6
#define ACK_PIN 7
#define ACK_PULSE_MS 500
#define NETWORK_WAIT_MS 90000LL
/* Camera capture starts first; Wi-Fi is requested this long afterwards. */
#define CAMERA_HEAD_START_MS 500

static const struct device *const trigger_port = DEVICE_DT_GET(DT_NODELABEL(gpio1));
static bool trigger_enabled;
static bool trigger_armed;

static const struct device *const uart_device =
    DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

K_MUTEX_DEFINE(uart_output_mutex);

static char input_buffer[INPUT_BUFFER_SIZE];
static size_t input_length;

static void serial_write_char_unlocked(char value)
{
    uart_poll_out(uart_device, value);
}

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

/* Timestamped diagnostics contain no credentials or image payload. */
static void diag_note(const char *event)
{
    char message[160];
    snprintf(message, sizeof(message), "[DIAG %u ms] %s\n",
             (unsigned int)k_uptime_get_32(), event);
    serial_write(message);
}

static void diag_wait_status(void)
{
    char message[160];
    struct wifi_event_debug info;

    wifi_manager_get_last_event_debug(&info);
    snprintf(message, sizeof(message),
             "WAIT_NETWORK assoc=%d ipv4=%d sntp=%d event=%d status=%d code=%d reason=%d",
             (int)wifi_manager_is_connected(), (int)wifi_manager_has_ip(),
             (int)time_sync_is_ready(), info.event_type, info.status,
             info.status_code, info.reason_code);
    diag_note(message);
}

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
        image_data_is_jpeg() ? "markers valid" : "markers invalid"
    );
    serial_write(message);

    serial_write(
        gmail_client_is_configured() ?
        "Gmail relay: Configured\n" :
        "Gmail relay: Configuration invalid\n"
    );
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

    if (net_addr_ntop(NET_AF_INET, &ipv4->sin_addr, address, sizeof(address)) != NULL) {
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

static int collect_base64_stats(
    const char *data,
    size_t length,
    void *context)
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
        (result == 0 && stats.bytes == image_base64_encoded_size()) ?
        "Base64 verification: PASSED\n" :
        "Base64 verification: FAILED\n"
    );
}

static bool handle_gmailreal(void)
{
    const uint8_t *raw_frame = NULL;
    size_t raw_length = 0;
    uint8_t *jpeg_workspace = NULL;
    size_t jpeg_capacity = 0;
    size_t jpeg_length = 0;
    char message[128];
    int result;

    if (supervisor_thread_image_email_busy()) {
        serial_write("\n[RealEmail] Other image email is busy.\n");
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }
    if (!wifi_manager_has_ip() || !time_sync_is_ready()) {
        serial_write("\n[RealEmail] Wi-Fi and SNTP time required.\n");
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }
    if (!gmail_client_is_configured()) {
        serial_write("\n[RealEmail] Gmail configuration invalid.\n");
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }

    diagnostic_led_set(DIAG_LED_CAPTURE);
    diag_note("CAPTURE_START");
    serial_write("\n[RealEmail] Capturing OV5640 frame...\n");
    camera_capture_enable_uart_dump(false);

    result = camera_capture_once(serial_write);
    if (result != 0) {
        snprintf(message, sizeof(message),
                 "[RealEmail] Camera capture failed: %d\n", result);
        serial_write(message);
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }

    result = camera_capture_get_last_rgb565(&raw_frame, &raw_length);
    if (result != 0) {
        serial_write("[RealEmail] Captured RGB565 frame unavailable.\n");
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }

    diagnostic_led_set(DIAG_LED_FRAME_READY);
    snprintf(message, sizeof(message), "CAPTURE_DONE RGB565_bytes=%u",
             (unsigned int)raw_length);
    diag_note(message);
    diag_note("JPEG_ENCODE_START");

    result = camera_capture_get_jpeg_workspace(&jpeg_workspace, &jpeg_capacity);
    if (result != 0) {
        serial_write("[RealEmail] No JPEG output workspace available.\n");
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }

    result = camera_jpeg_encode_rgb565(
        raw_frame,
        raw_length,
        jpeg_workspace,
        jpeg_capacity,
        &jpeg_length
    );
    if (result != 0) {
        snprintf(message, sizeof(message),
                 "[RealEmail] JPEG encoding failed: %d (capacity %u bytes)\n",
                 result, (unsigned int)jpeg_capacity);
        serial_write(message);
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }

    snprintf(message, sizeof(message),
        "[RealEmail] Encoded JPEG: %u bytes, uploading...\n",
        (unsigned int)jpeg_length);
    serial_write(message);

    snprintf(message, sizeof(message), "JPEG_DONE bytes=%u", (unsigned int)jpeg_length);
    diag_note(message);
    diag_note("UPLOAD_START");
    result = gmail_send_camera_image(serial_write, jpeg_workspace, jpeg_length);
    if (result == GMAIL_RESULT_REDIRECT || result == 0) {
        diagnostic_led_set(DIAG_LED_UPLOAD_OK);
        snprintf(message, sizeof(message), "UPLOAD_RESPONSE_ACCEPTED result=%d (inbox not verified)", result);
        diag_note(message);
        serial_write("[RealEmail] Upload acknowledged. Check inbox.\n");
        return true;
    } else {
        snprintf(message, sizeof(message),
                "[RealEmail] Gmail upload failed: %d\n", result);
        serial_write(message);
        diagnostic_led_set(DIAG_LED_FAILURE);
        return false;
    }
}

/* Send the JPEG produced by the capture thread. Network must already be up. */
static bool upload_captured_jpeg(void)
{
    const uint8_t *jpeg = NULL;
    size_t length = 0;
    char message[96];
    int result;

    if (!gmail_client_is_configured()) {
        serial_write("[Trigger] Gmail configuration invalid.\n");
        return false;
    }
    if (capture_thread_get_jpeg(&jpeg, &length) != 0) {
        serial_write("[Trigger] No JPEG available.\n");
        return false;
    }
    diag_note("UPLOAD_START");
    result = gmail_send_camera_image(serial_write, jpeg, length);
    if (result == GMAIL_RESULT_REDIRECT || result == 0) {
        diagnostic_led_set(DIAG_LED_UPLOAD_OK);
        snprintf(message, sizeof(message),
                 "UPLOAD_RESPONSE_ACCEPTED result=%d (inbox not verified)", result);
        diag_note(message);
        return true;
    }
    snprintf(message, sizeof(message), "[Trigger] Gmail upload failed: %d\n", result);
    serial_write(message);
    return false;
}

/* The main loop owns GPIO-triggered requests; capture runs in its own thread. */
static void trigger_poll(void)
{
    int level;
    int ret;
    int64_t deadline;
    int64_t next_note;
    bool ip_reported = false;
    bool sent;

    if (!trigger_enabled) {
        return;
    }
    level = gpio_pin_get(trigger_port, TRIGGER_PIN);
    if (level < 0) {
        trigger_enabled = false;
        diagnostic_led_set(DIAG_LED_FAILURE);
        diag_note("TRIGGER_GPIO_READ_FAILED");
        serial_write("[Trigger] GPIO read failed.\n");
        return;
    }
    if (level == 0) {
        if (!trigger_armed) {
            diag_note("TRIGGER_ARMED_LOW");
        }
        trigger_armed = true;
        return;
    }
    if (!trigger_armed) {
        return;
    }
    trigger_armed = false;
    diag_note("TRIGGER_RECEIVED GPIO38 HIGH");
    serial_write("\n[Trigger] MG24 request received.\n");
    deadline = k_uptime_get() + NETWORK_WAIT_MS;

    /* 1. Camera first: capture + JPEG encode run in their own thread. */
    if (capture_thread_request() != 0) {
        diagnostic_led_set(DIAG_LED_FAILURE);
        diag_note("CAPTURE_BUSY_NO_ACK");
        return;
    }
    diag_note("CAPTURE_REQUESTED");

    /* 2. Wi-Fi second, after a short head start for the camera stream. The
     *    network thread connects and syncs time while the camera works. */
    k_msleep(CAMERA_HEAD_START_MS);
    diag_note("WIFI_REQUEST");
    network_thread_request_connect();

    /* 3. Wait for BOTH: JPEG ready and Wi-Fi/IP/SNTP ready. */
    next_note = k_uptime_get();
    while (1) {
        int64_t now = k_uptime_get();
        uint32_t events = k_event_test(&pipeline_events,
                                       EVENT_IMAGE_READY | EVENT_IMAGE_FAILED);
        bool network_ready = wifi_manager_has_ip() && time_sync_is_ready();

        if ((events & EVENT_IMAGE_FAILED) != 0U) {
            diagnostic_led_set(DIAG_LED_FAILURE);
            diag_note("CAPTURE_FAILED_NO_ACK; see preceding error");
            return;
        }
        if (wifi_manager_has_ip() && !ip_reported) {
            ip_reported = true;
            diag_note("WIFI_IPV4_READY");
        } else if (!wifi_manager_has_ip() && ip_reported) {
            ip_reported = false;
            diag_note("WIFI_IPV4_LOST");
        }
        if ((events & EVENT_IMAGE_READY) != 0U && network_ready) {
            break;
        }
        if (now >= next_note) {
            diag_wait_status();
            next_note = now + 5000;
        }
        if (now >= deadline) {
            diagnostic_led_set(DIAG_LED_FAILURE);
            diag_note((events & EVENT_IMAGE_READY) != 0U ?
                      "NETWORK_TIMEOUT_NO_ACK" : "CAPTURE_TIMEOUT_NO_ACK");
            serial_write("[Trigger] Timeout waiting for image/network. No ACK.\n");
            return;
        }
        k_msleep(100);
    }
    diag_note("IMAGE_AND_NETWORK_READY");
    diagnostic_led_set(DIAG_LED_IP_READY);

    /* 4. Upload the JPEG that is already in memory. */
    sent = upload_captured_jpeg();
    if (!sent) {
        diagnostic_led_set(DIAG_LED_FAILURE);
        diag_note("PIPELINE_FAILED_NO_ACK; see preceding error");
        serial_write("[Trigger] Upload failed. No ACK.\n");
        return;
    }

    /* Success means the existing relay accepted the HTTP request. */
    ret = gpio_pin_set(trigger_port, ACK_PIN, 1);
    if (ret != 0) {
        diagnostic_led_set(DIAG_LED_FAILURE);
        diag_note("ACK_GPIO_SET_FAILED");
        serial_write("[Trigger] ACK GPIO error.\n");
        return;
    }
    diag_note("ACK_HIGH GPIO39");
    serial_write("[Trigger] Upload acknowledged; ACK HIGH.\n");
    k_msleep(ACK_PULSE_MS);
    ret = gpio_pin_set(trigger_port, ACK_PIN, 0);
    if (ret != 0) {
        trigger_enabled = false;
        diagnostic_led_set(DIAG_LED_FAILURE);
        diag_note("ACK_GPIO_CLEAR_FAILED");
        serial_write("[Trigger] ACK clear error.\n");
        return;
    }
    diag_note("ACK_LOW GPIO39");
    serial_write("[Trigger] ACK LOW; waiting for next request.\n");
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
        if (wifi_manager_has_ip()) {
            serial_write("\nWi-Fi is already connected.\n");
        } else {
            network_thread_request_connect();
            serial_write("\nWi-Fi connect/retry request queued.\n");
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
            serial_write("\nERROR: Wi-Fi not ready.\n");
        } else {
            network_thread_request_time_sync();
            serial_write("\nSNTP synchronization request queued.\n");
        }
    } else if (strcmp(input_buffer, "gmailimage") == 0) {
        result = supervisor_thread_request_image_email();
        if (result == 0) {
            serial_write("\n[Main] Image email request queued.\n");
        } else if (result == -EAGAIN) {
            serial_write("\nERROR: Pipeline or network not ready.\n");
        } else if (result == -EBUSY) {
            serial_write("\nERROR: Image email already pending.\n");
        } else {
            serial_write("\nERROR: Could not queue image email.\n");
        }
    } else if (strcmp(input_buffer, "https") == 0 ||
               strcmp(input_buffer, "gmail") == 0) {
        if (supervisor_thread_image_email_busy()) {
            serial_write("\nERROR: Image email transmission is busy.\n");
            return;
        }
        if (!wifi_manager_has_ip() || !time_sync_is_ready()) {
            serial_write("\nERROR: Wi-Fi and synchronized clock required.\n");
            return;
        }

        if (strcmp(input_buffer, "https") == 0) {
            result = https_client_test(serial_write);
            serial_write(result == 0 ? "HTTPS test: PASSED\n" : "HTTPS test: FAILED\n");
        } else {
            result = gmail_send_test(serial_write);
            if (result == GMAIL_RESULT_REDIRECT) {
                serial_write("Google returned a redirect. Check inbox before retrying.\n");
            } else if (result == 0) {
                serial_write("Gmail request completed; confirm delivery in inbox.\n");
            } else {
                snprintf(message, sizeof(message), "Gmail request failed: %d\n", result);
                serial_write(message);
            }
        }
    } else if (strcmp(input_buffer, "gmailreal") == 0) {
        handle_gmailreal();
    } else if (strcmp(input_buffer, "camid") == 0) {
        camera_probe_id(serial_write);
    } else if (strcmp(input_buffer, "camdev") == 0) {
        camera_probe_video(serial_write);
    } else if (strcmp(input_buffer, "camcapture") == 0) {
        camera_capture_enable_uart_dump(true);
        serial_write("\n[Capture] UART RGB565 export enabled.\n");
        camera_capture_once(serial_write);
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
    int led_result = diagnostic_led_init();

    if (!device_is_ready(uart_device)) {
        diagnostic_led_set(DIAG_LED_FAILURE);
        return 0;
    }
    diag_note("BOOT ESP32-S3 main entered (22 parallel capture)");
    if (led_result != 0) {
        char message[80];
        snprintf(message, sizeof(message), "LED_INIT_FAILED rc=%d", led_result);
        diag_note(message);
    } else {
        diag_note("LED_READY GPIO40");
    }

    serial_write(
        "\n====================================\n"
        "ESP32-S3 OV5640 Image Email System\n"
        "====================================\n"
    );

    show_menu();

    network_thread_start(serial_write);
    supervisor_thread_start(serial_write);
    capture_thread_start(serial_write);

    if (device_is_ready(trigger_port) &&
        gpio_pin_configure(trigger_port, ACK_PIN, GPIO_OUTPUT_INACTIVE) == 0 &&
        gpio_pin_configure(trigger_port, TRIGGER_PIN, GPIO_INPUT) == 0) {
        trigger_enabled = true;
        diag_note("TRIGGER_GPIO_READY; waiting for low then high");
        serial_write("[Trigger] READY - GPIO38 input, GPIO39 ACK.\n");
    } else {
        diagnostic_led_set(DIAG_LED_FAILURE);
        diag_note("TRIGGER_GPIO_INIT_FAILED");
        serial_write("[Trigger] GPIO initialization failed.\n");
    }

    print_prompt();

    while (1) {
        trigger_poll();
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