#include <zephyr/net/socket.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

#include "gmail_client.h"
#include "gmail_config.h"
#include "image_data.h"
#include "image_base64.h"
#include "time_sync.h"
#include "tls_transport.h"

#define GMAIL_HOST "script.google.com"
#define GMAIL_CA_TAG 26

static const unsigned char gts_root_r4[] = {
#include "gts_root_r4_der.inc"
};

/* Configuration uses a Base64 token; no quoted or control characters allowed. */
static bool token_is_safe_for_json(const char *token)
{
    size_t length = strlen(token);

    if (length == 0U || length > 100U || strstr(token, "YOUR_") != NULL) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        char c = token[i];
        if (!((c >= 'A' && c <= 'Z') ||
              (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') ||
              c == '+' || c == '/' || c == '=' ||
              c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

bool gmail_client_is_configured(void)
{
    const char *path = GMAIL_WEBAPP_PATH;
    size_t length = strlen(path);

    if (strncmp(path, "/macros/s/", 10) != 0 ||
        length <= 15U ||
        strcmp(path + length - 5U, "/exec") != 0 ||
        strstr(path, "YOUR_") != NULL ||
        strpbrk(path, "\r\n \t?&#") != NULL) {
        return false;
    }
    return token_is_safe_for_json(GMAIL_DEVICE_TOKEN);
}

static int base64_to_tls(const char *data, size_t length, void *context)
{
    int *socket_fd = (int *)context;
    if (socket_fd == NULL) {
        return -EINVAL;
    }
    return tls_transport_send_all(*socket_fd, data, length);
}

static int gmail_send_request(gmail_output_t output, bool include_image,
                              const uint8_t *jpeg_data, size_t jpeg_length)
{
    char json_prefix[192];
    char headers[768];
    char message[100];
    size_t prefix_length;
    size_t body_length;
    int length;
    int socket_fd;
    int result;
    int http_status;

    output(include_image ? "\nESP32-S3 Gmail JPEG upload\n" :
                           "\nESP32-S3 Gmail test\n");

    if (!time_sync_is_ready()) {
        output("ERROR: System clock not synchronized.\n");
        return -EACCES;
    }
    if (!gmail_client_is_configured()) {
        output("ERROR: Gmail configuration is invalid.\n");
        return -EINVAL;
    }
    if (include_image &&
        (jpeg_data == NULL || jpeg_length < 4U ||
         jpeg_data[0] != 0xFFU || jpeg_data[1] != 0xD8U ||
         jpeg_data[jpeg_length - 2U] != 0xFFU ||
         jpeg_data[jpeg_length - 1U] != 0xD9U ||
         !image_base64_selftest())) {
        output("ERROR: JPEG markers or Base64 test invalid.\n");
        return -EINVAL;
    }

    length = snprintf(json_prefix, sizeof(json_prefix),
                      include_image ?
                      "{\"token\":\"%s\",\"type\":\"image\",\"jpeg_base64\":\"" :
                      "{\"token\":\"%s\",\"type\":\"test\"}",
                      GMAIL_DEVICE_TOKEN);
    if (length < 0 || length >= (int)sizeof(json_prefix)) {
        output("ERROR: JSON prefix exceeds buffer size.\n");
        return -ENOMEM;
    }
    prefix_length = (size_t)length;
    body_length = prefix_length;
    if (include_image) {
        body_length += image_base64_encoded_size_for(jpeg_length) + 2U;  /* closing quote + brace */
    }

    length = snprintf(headers, sizeof(headers),
                      "POST %s HTTP/1.1\r\n"
                      "Host: " GMAIL_HOST "\r\n"
                      "Content-Type: application/json\r\n"
                      "Content-Length: %u\r\n"
                      "Connection: close\r\n\r\n",
                      GMAIL_WEBAPP_PATH, (unsigned int)body_length);
    if (length < 0 || length >= (int)sizeof(headers)) {
        output("ERROR: HTTP request headers exceed buffer size.\n");
        return -ENOMEM;
    }

    socket_fd = tls_transport_open(GMAIL_HOST, GMAIL_CA_TAG,
                                   gts_root_r4, sizeof(gts_root_r4), output);
    if (socket_fd < 0) {
        return socket_fd;
    }
    output("Google TLS connection established.\n");

    result = tls_transport_send_all(socket_fd, headers, (size_t)length);
    if (result != 0) {
        output("ERROR: HTTP headers failed to transmit.\n");
        goto cleanup;
    }
    result = tls_transport_send_all(socket_fd, json_prefix, prefix_length);
    if (result != 0) {
        output("ERROR: JSON prefix failed to transmit.\n");
        goto cleanup;
    }
    if (include_image) {
        output("Streaming JPEG Base64 data...\n");
        result = image_base64_stream_bytes(jpeg_data, jpeg_length,
                                           base64_to_tls, &socket_fd);
        if (result != 0) {
            output("ERROR: JPEG stream transmission failed.\n");
            goto cleanup;
        }
        result = tls_transport_send_all(socket_fd, "\"}", 2U);
        if (result != 0) {
            output("ERROR: Closing JSON characters failed to transmit.\n");
            goto cleanup;
        }
        output("JPEG data transmitted successfully.\n");
    }
    output("Gmail POST request sent.\n");

    result = tls_transport_http_status(socket_fd, &http_status);
    if (result != 0) {
        output("ERROR: Could not read Google's HTTP status.\n");
        goto cleanup;
    }
    snprintf(message, sizeof(message), "Google HTTP status: %d\n", http_status);
    output(message);

    if (http_status == 302 || http_status == 303) {
        /* Google Apps Script ContentService redirects its JSON response.
         * We have not read the response body, so this is NOT delivery proof.
         * Never re-POST to the Location header. Check inbox before retrying.
         */
        output("Google redirected its response; check the Gmail inbox.\n");
        result = GMAIL_RESULT_REDIRECT;
    } else {
        output("Unexpected Google response. Check Apps Script executions.\n");
        result = -EPROTO;
    }

cleanup:
    zsock_close(socket_fd);
    return result;
}

int gmail_send_test(gmail_output_t output)
{
    return gmail_send_request(output, false, NULL, 0U);
}

int gmail_send_image(gmail_output_t output)
{
    return gmail_send_request(output, true, stored_jpeg, stored_jpeg_size);
}

int gmail_send_camera_image(gmail_output_t output,
                            const uint8_t *jpeg, size_t jpeg_length)
{
    return gmail_send_request(output, true, jpeg, jpeg_length);
}
