#include <zephyr/net/socket.h>

#include <errno.h>
#include <stdio.h>

#include "https_client.h"
#include "tls_transport.h"

#define HTTPS_HOST "valid-isrgrootx1.letsencrypt.org"
#define HTTPS_CA_TAG 25

static const unsigned char isrg_root_x1[] = {
#include "isrgrootx1_der.inc"
};

static const char request[] =
    "GET / HTTP/1.1\r\n"
    "Host: " HTTPS_HOST "\r\n"
    "Connection: close\r\n\r\n";

int https_client_test(https_output_callback_t output)
{
    int socket_fd;
    int result;
    int status;
    char message[80];

    output("\nHTTPS test started\n");
    socket_fd = tls_transport_open(HTTPS_HOST, HTTPS_CA_TAG,
                                   isrg_root_x1, sizeof(isrg_root_x1), output);
    if (socket_fd < 0) {
        return socket_fd;
    }

    output("TLS connection established.\n");
    result = tls_transport_send_all(socket_fd, request, sizeof(request) - 1U);
    if (result != 0) {
        output("HTTPS request transmission failed.\n");
        goto cleanup;
    }

    result = tls_transport_http_status(socket_fd, &status);
    if (result != 0) {
        output("Unable to read the HTTP status line.\n");
        goto cleanup;
    }

    snprintf(message, sizeof(message), "HTTP status: %d\n", status);
    output(message);
    result = (status == 200) ? 0 : -EPROTO;

cleanup:
    zsock_close(socket_fd);
    return result;
}
