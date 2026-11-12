
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>

#include "gmail_client.h"
#include "gmail_config.h"
#include "time_sync.h"
#include "image_data.h"
#include "image_base64.h"
#define GMAIL_HOST "script.google.com"
#define GMAIL_PORT "443"
#define GMAIL_CA_TAG 26

static const unsigned char google_ca[] = {
#include "gts_root_r4_der.inc"
};

static void show_error(
    gmail_output_t output,
    const char *stage,
    int error_code)
{
    char message[120];

    snprintf(message, sizeof(message),
             "Gmail error at %s: %d\n",
             stage, error_code);

    output(message);
}

/* Send all bytes, including partial socket writes. */
static int send_all(
    int socket_fd,
    const char *data,
    size_t length)
{
    size_t sent_total = 0;

    while (sent_total < length) {

        int sent = zsock_send(
            socket_fd,
            data + sent_total,
            length - sent_total,
            0
        );

        if (sent <= 0) {
            return sent < 0 ? -errno : -EIO;
        }

        sent_total += (size_t)sent;
    }

    return 0;
}


/*
 * Forward each Base64 block directly to
 * the established HTTPS socket.
 *
 * context points to the socket descriptor.
 */
static int gmail_base64_socket_output(
    const char *data,
    size_t length,
    void *context)
{
    int *socket_fd = (int *)context;

    if (socket_fd == NULL) {
        return -EINVAL;
    }

    return send_all(
        *socket_fd,
        data,
        length
    );
}


static int gmail_send_request(
    gmail_output_t output,
    bool include_image)
{
    struct zsock_addrinfo hints = {0};
    struct zsock_addrinfo *addresses = NULL;

    sec_tag_t tags[] = { GMAIL_CA_TAG };

    char json[192];
    char headers[768];
    char response[512];
    char message[100];

    int socket_fd = -1;
    int result = -EIO;
    int status_code = 0;
    int verify_mode = ZSOCK_TLS_PEER_VERIFY_REQUIRED;
    int length;

    size_t json_prefix_length;
    size_t base64_length = 0;
    size_t body_length;

    if (include_image) {
        output("\nESP32-S3 Gmail JPEG Upload\n");
    } else {
        output("\nESP32-S3 Gmail Test\n");
    }

    /* Do not establish HTTPS with an unsynchronized clock. */
    if (!time_sync_is_ready()) {
        output("ERROR: Run time before Gmail.\n");
        return -EACCES;
    }


    /* Check the Apps Script deployment path. */
    if (strncmp(GMAIL_WEBAPP_PATH, "/macros/s/", 10) != 0) {

        output("ERROR: Gmail path must begin with /macros/s/\n");
        output("Do not include https://script.google.com\n");
        return -EINVAL;
    }

    /* Check the deployment endpoint. */
    if (strstr(GMAIL_WEBAPP_PATH, "/exec") == NULL) {

        output("ERROR: Gmail path must contain /exec\n");
        return -EINVAL;
    }

    /* Check token length without exposing the token. */
    if (strlen(GMAIL_DEVICE_TOKEN) == 0 ||
        strlen(GMAIL_DEVICE_TOKEN) > 100) {

        output("ERROR: Invalid DEVICE_TOKEN length.\n");
        return -EINVAL;
    }

    /* Reject unexpected line breaks. */
    if (strpbrk(GMAIL_WEBAPP_PATH, "\r\n") != NULL) {

        output("ERROR: Gmail path contains a newline.\n");
        return -EINVAL;
    }

    /* Reject placeholder configuration. */
    if (strstr(GMAIL_WEBAPP_PATH, "YOUR_") != NULL ||
        strstr(GMAIL_DEVICE_TOKEN, "YOUR_") != NULL) {

        output("ERROR: Replace Gmail configuration placeholders.\n");
        return -EINVAL;
    }

    output("Gmail configuration: VALID\n");



    /*
    * Build the JSON request prefix.
    *
    * For a text message:
    * {"token":"...","type":"test"}
    *
    * For an image:
    * {"token":"...","type":"image","jpeg_base64":"<data>"}
    */
    if (include_image) {

        if (!image_data_is_jpeg()) {
            output("ERROR: Stored JPEG markers are invalid.\n");
            return -EINVAL;
        }

        if (!image_base64_selftest()) {
            output("ERROR: Base64 self-test failed.\n");
            return -EINVAL;
        }

        length = snprintf(
            json,
            sizeof(json),
            "{\"token\":\"%s\",\"type\":\"image\","
            "\"jpeg_base64\":\"",
            GMAIL_DEVICE_TOKEN
        );

        base64_length = image_base64_encoded_size();

    } else {

        length = snprintf(
            json,
            sizeof(json),
            "{\"token\":\"%s\",\"type\":\"test\"}",
            GMAIL_DEVICE_TOKEN
        );
    }

    if (length < 0 || length >= sizeof(json)) {
        output("ERROR: JSON buffer too small.\n");
        return -ENOMEM;
    }

    json_prefix_length = (size_t)length;

    /*
    * The image request ends with two characters:
    * "}
    */
    body_length = json_prefix_length + base64_length;

    if (include_image) {
        body_length += 2;
    }


    if (length < 0 || length >= sizeof(json)) {
        output("ERROR: JSON buffer too small.\n");
        return -ENOMEM;
    }

    /*
     * The token generated earlier uses Base64 characters,
     * so it does not require additional JSON escaping.
     */
    length = snprintf(
        headers,
        sizeof(headers),
        "POST %s HTTP/1.1\r\n"
        "Host: " GMAIL_HOST "\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %u\r\n"
        "Connection: close\r\n"
        "\r\n",
        GMAIL_WEBAPP_PATH,
        (unsigned int)body_length
    );

    if (length < 0 || length >= sizeof(headers)) {
        output("ERROR: HTTP header buffer too small.\n");
        return -ENOMEM;
    }

    /* Register Google's trusted CA certificate. */
    result = tls_credential_add(
        GMAIL_CA_TAG,
        TLS_CREDENTIAL_CA_CERTIFICATE,
        google_ca,
        sizeof(google_ca)
    );

    if (result != 0 && result != -EEXIST) {
        show_error(output, "CA registration", result);
        return result;
    }

    /* Resolve script.google.com. */
    hints.ai_family = NET_AF_INET;
    hints.ai_socktype = NET_SOCK_STREAM;

    result = zsock_getaddrinfo(
        GMAIL_HOST,
        GMAIL_PORT,
        &hints,
        &addresses
    );

    if (result != 0 || addresses == NULL) {
        output("ERROR: Google DNS resolution failed.\n");
        return -EHOSTUNREACH;
    }

    output("Google DNS lookup successful.\n");

    /* Create a TLS socket. */
    socket_fd = zsock_socket(
        NET_AF_INET,
        NET_SOCK_STREAM,
        IPPROTO_TLS_1_2
    );

    if (socket_fd < 0) {
        result = -errno;
        show_error(output, "socket", result);
        goto cleanup;
    }

    /* Configure certificate trust. */
    result = zsock_setsockopt(
        socket_fd,
        ZSOCK_SOL_TLS,
        ZSOCK_TLS_SEC_TAG_LIST,
        tags,
        sizeof(tags)
    );

    if (result < 0) {
        result = -errno;
        show_error(output, "CA tag", result);
        goto cleanup;
    }

    /* Require server certificate verification. */
    result = zsock_setsockopt(
        socket_fd,
        ZSOCK_SOL_TLS,
        ZSOCK_TLS_PEER_VERIFY,
        &verify_mode,
        sizeof(verify_mode)
    );

    if (result < 0) {
        result = -errno;
        show_error(output, "peer verification", result);
        goto cleanup;
    }

    /* Verify the hostname against the certificate. */
    result = zsock_setsockopt(
        socket_fd,
        ZSOCK_SOL_TLS,
        ZSOCK_TLS_HOSTNAME,
        GMAIL_HOST,
        sizeof(GMAIL_HOST)
    );

    if (result < 0) {
        result = -errno;
        show_error(output, "hostname", result);
        goto cleanup;
    }

    output("Connecting to Google using TLS...\n");

    result = zsock_connect(
        socket_fd,
        addresses->ai_addr,
        addresses->ai_addrlen
    );

    if (result < 0) {
        result = -errno;
        show_error(output, "TLS handshake", result);
        goto cleanup;
    }

    output("Google TLS connection established.\n");

    /* Send headers first. */
    result = send_all(
        socket_fd,
        headers,
        strlen(headers)
    );

    if (result != 0) {
        show_error(output, "HTTP headers", result);
        goto cleanup;
    }


    /* First send the JSON prefix. */
    result = send_all(
        socket_fd,
        json,
        json_prefix_length
    );

    if (result != 0) {
        show_error(output, "JSON prefix", result);
        goto cleanup;
    }

    if (include_image) {

        output("Streaming JPEG Base64 data...\n");

        /*
        * The encoder calls our socket callback
        * for each generated 1 KB block.
        */
        result = image_base64_stream(
            gmail_base64_socket_output,
            &socket_fd
        );

        if (result != 0) {
            show_error(output, "JPEG upload", result);
            goto cleanup;
        }

        /* Close the Base64 string and JSON object. */
        result = send_all(
            socket_fd,
            "\"}",
            2
        );

        if (result != 0) {
            show_error(output, "JSON ending", result);
            goto cleanup;
        }

        output("JPEG data transmitted successfully.\n");
    }

    output("Gmail POST request sent.\n");
    /*
     * Read the first response.
     *
     * Apps Script's ContentService normally redirects
     * the client to script.googleusercontent.com.
     */
    result = zsock_recv(
        socket_fd,
        response,
        sizeof(response) - 1,
        0
    );

    if (result <= 0) {
        result = result < 0 ? -errno : -EIO;
        show_error(output, "HTTP response", result);
        goto cleanup;
    }

    response[result] = '\0';

    if (sscanf(
            response,
            "HTTP/%*d.%*d %d",
            &status_code) != 1) {

        output("ERROR: Invalid HTTP response.\n");
        result = -EPROTO;
        goto cleanup;
    }

    snprintf(
        message,
        sizeof(message),
        "Google HTTP Status: %d\n",
        status_code
    );

    output(message);

    if (status_code == 302 || status_code == 303) {

        output("Google returned a redirect.\n");
        output("Email delivery is not yet confirmed.\n");
        output("Check Gmail inbox and Apps Script executions.\n");

        result = 1;

    } else {

        output("Unexpected HTTP status.\n");
        output("Check Apps Script deployment and executions.\n");

        result = -EPROTO;
    }

cleanup:

    if (socket_fd >= 0) {
        zsock_close(socket_fd);
    }

    if (addresses != NULL) {
        zsock_freeaddrinfo(addresses);
    }

    return result;
}


/* Existing text-only Gmail command. */
int gmail_send_test(gmail_output_t output)
{
    return gmail_send_request(output, false);
}

/* New JPEG attachment command. */
int gmail_send_image(gmail_output_t output)
{
    return gmail_send_request(output, true);
}