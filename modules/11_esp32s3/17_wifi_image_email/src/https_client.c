
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "https_client.h"

#define HTTPS_HOST "valid-isrgrootx1.letsencrypt.org"
#define HTTPS_PORT "443"

#define HTTPS_CA_TAG 25

/* Official ISRG Root X1 CA certificate */
static const unsigned char ca_certificate[] = {
#include "isrgrootx1_der.inc"
};

/* Small HTTP GET request */
static const char http_request[] =
    "GET / HTTP/1.1\r\n"
    "Host: " HTTPS_HOST "\r\n"
    "Connection: close\r\n"
    "\r\n";

/* Show the location and value of an error. */
static void show_https_error(
    https_output_callback_t output,
    const char *stage,
    int error_code)
{
    char message[100];

    snprintf(
        message,
        sizeof(message),
        "HTTPS error at %s: %d\n",
        stage,
        error_code
    );

    output(message);
}


/* ---------------------------------------------------
 * Function: test_tcp_connection
 *
 * Check whether the ESP32-S3 can establish a
 * regular TCP connection to port 443.
 *
 * No HTTP data or credentials are transmitted.
 * --------------------------------------------------- */
static int test_tcp_connection(
    const struct zsock_addrinfo *address,
    https_output_callback_t output)
{
    int tcp_socket;
    int result;
    int saved_error = 0;

    int64_t start_time;
    int64_t elapsed_time;

    char message[120];

    output("\nTesting plain TCP connection to port 443...\n");

    /* Create a normal TCP socket without TLS. */
    tcp_socket = zsock_socket(
        NET_AF_INET,
        NET_SOCK_STREAM,
        NET_IPPROTO_TCP
    );

    if (tcp_socket < 0) {
        result = -errno;
        show_https_error(output, "TCP socket", result);
        return result;
    }

    start_time = k_uptime_get();

    /* Attempt TCP connection to the resolved server. */
    result = zsock_connect(
        tcp_socket,
        address->ai_addr,
        address->ai_addrlen
    );

    elapsed_time = k_uptime_get() - start_time;

    if (result < 0) {
        saved_error = errno;
    }

    /* Close the test connection. */
    zsock_close(tcp_socket);

    if (result == 0) {

        snprintf(
            message,
            sizeof(message),
            "TCP connection successful in %lld ms\n",
            (long long)elapsed_time
        );

        output(message);
        return 0;

    } else {

        snprintf(
            message,
            sizeof(message),
            "TCP connection failed: -%d (%lld ms)\n",
            saved_error,
            (long long)elapsed_time
        );

        output(message);
        return -saved_error;
    }
}


/* Connect using TLS and request a webpage. */
int https_client_test(https_output_callback_t output)
{
    struct zsock_addrinfo hints = {0};
    struct zsock_addrinfo *addresses = NULL;

    sec_tag_t security_tags[] = { HTTPS_CA_TAG };

    char response[256];

    char timing_message[100];
    int64_t tls_start_time;
    int64_t tls_elapsed_time;

    int socket_fd = -1;
    int result;
    int verify_mode = ZSOCK_TLS_PEER_VERIFY_REQUIRED;

    size_t bytes_sent = 0;
    size_t request_length = sizeof(http_request) - 1;

    output("\nHTTPS Test Started\n");

    /* 1. Register the trusted root certificate. */
    result = tls_credential_add(
        HTTPS_CA_TAG,
        TLS_CREDENTIAL_CA_CERTIFICATE,
        ca_certificate,
        sizeof(ca_certificate)
    );

    if (result != 0 && result != -EEXIST) {
        show_https_error(output, "certificate", result);
        return result;
    }

    output("CA certificate loaded.\n");

    /* 2. Resolve the server address. */
    hints.ai_family = NET_AF_INET;
    hints.ai_socktype = NET_SOCK_STREAM;

    result = zsock_getaddrinfo(
        HTTPS_HOST,
        HTTPS_PORT,
        &hints,
        &addresses
    );

    if (result != 0 || addresses == NULL) {
        show_https_error(output, "DNS", result);
        return -EHOSTUNREACH;
    }

    output("Server DNS lookup successful.\n");

    /* Test TCP independently before TLS. */
    result = test_tcp_connection(addresses, output);

    if (result != 0) {
        goto cleanup;
    }    

    /* 3. Create a secure TLS socket. */
    socket_fd = zsock_socket(
        NET_AF_INET,
        NET_SOCK_STREAM,
        IPPROTO_TLS_1_2
    );

    if (socket_fd < 0) {
        result = -errno;
        show_https_error(output, "socket creation", result);
        goto cleanup;
    }

    /* 4. Configure trusted certificates. */
    result = zsock_setsockopt(
        socket_fd,
        ZSOCK_SOL_TLS,
        ZSOCK_TLS_SEC_TAG_LIST,
        security_tags,
        sizeof(security_tags)
    );

    if (result < 0) {
        result = -errno;
        show_https_error(output, "CA tag", result);
        goto cleanup;
    }

    /* 5. Verify the server hostname. */
    result = zsock_setsockopt(
        socket_fd,
        ZSOCK_SOL_TLS,
        ZSOCK_TLS_HOSTNAME,
        HTTPS_HOST,
        sizeof(HTTPS_HOST)
    );

    if (result < 0) {
        result = -errno;
        show_https_error(output, "hostname", result);
        goto cleanup;
    }

    /* Require certificate verification. */
    result = zsock_setsockopt(
        socket_fd,
        ZSOCK_SOL_TLS,
        ZSOCK_TLS_PEER_VERIFY,
        &verify_mode,
        sizeof(verify_mode)
    );

    if (result < 0) {
        result = -errno;
        show_https_error(output, "peer verification", result);
        goto cleanup;
    }

    /* 6. Establish an encrypted connection. */

    output("Starting TLS connection...\n");

    tls_start_time = k_uptime_get();

    result = zsock_connect(
        socket_fd,
        addresses->ai_addr,
        addresses->ai_addrlen
    );

    tls_elapsed_time = k_uptime_get() - tls_start_time;

    snprintf(
        timing_message,
        sizeof(timing_message),
        "TLS connection elapsed time: %lld ms\n",
        (long long)tls_elapsed_time
    );

    output(timing_message);


    if (result < 0) {
        result = -errno;
        show_https_error(output, "TLS connection", result);
        goto cleanup;
    }

    output("TLS connection established.\n");

    /* 7. Send the complete HTTP request. */
    while (bytes_sent < request_length) {

        result = zsock_send(
            socket_fd,
            http_request + bytes_sent,
            request_length - bytes_sent,
            0
        );

        if (result <= 0) {
            result = (result < 0) ? -errno : -EIO;
            show_https_error(output, "HTTP send", result);
            goto cleanup;
        }

        bytes_sent += (size_t)result;
    }

    output("HTTP GET request sent.\n");

    /* 8. Read the beginning of the response. */
    result = zsock_recv(
        socket_fd,
        response,
        sizeof(response) - 1,
        0
    );

    if (result <= 0) {
        result = (result < 0) ? -errno : -EIO;
        show_https_error(output, "HTTP receive", result);
        goto cleanup;
    }

    response[result] = '\0';

    /* Display only the first HTTP response line. */
    char *line_end = strchr(response, '\n');

    if (line_end != NULL) {
        *line_end = '\0';
    }

    output("Server response: ");
    output(response);
    output("\n");

    if (strncmp(response, "HTTP/", 5) != 0) {
        result = -EPROTO;
    } else {
        result = 0;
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
