#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "tls_transport.h"

#define TLS_PORT "443"
#define SOCKET_TIMEOUT_SECONDS 15

static void report_error(tls_output_t output, const char *stage, int error)
{
    char text[112];

    if (output == NULL) {
        return;
    }

    snprintf(text, sizeof(text), "TLS %s failed: %d\n", stage, error);
    output(text);
}

int tls_transport_open(const char *hostname, int ca_tag,
                       const uint8_t *ca_der, size_t ca_length,
                       tls_output_t output)
{
    struct zsock_addrinfo hints = {0};
    struct zsock_addrinfo *addresses = NULL;
    struct zsock_timeval timeout = {
        .tv_sec = SOCKET_TIMEOUT_SECONDS,
        .tv_usec = 0,
    };
    sec_tag_t tags[1];
    int verify_mode = ZSOCK_TLS_PEER_VERIFY_REQUIRED;
    int socket_fd = -1;
    int result;

    if (hostname == NULL || ca_der == NULL || ca_length == 0U) {
        return -EINVAL;
    }

    tags[0] = (sec_tag_t)ca_tag;

    result = tls_credential_add(tags[0], TLS_CREDENTIAL_CA_CERTIFICATE,
                                ca_der, ca_length);
    if (result != 0 && result != -EEXIST) {
        report_error(output, "certificate registration", result);
        return result;
    }

    hints.ai_family = NET_AF_INET;
    hints.ai_socktype = NET_SOCK_STREAM;

    result = zsock_getaddrinfo(hostname, TLS_PORT, &hints, &addresses);
    if (result != 0 || addresses == NULL) {
        report_error(output, "DNS lookup", result);
        if (addresses != NULL) {
            zsock_freeaddrinfo(addresses);
        }
        return -EHOSTUNREACH;
    }

    socket_fd = zsock_socket(NET_AF_INET, NET_SOCK_STREAM, IPPROTO_TLS_1_2);
    if (socket_fd < 0) {
        result = -errno;
        report_error(output, "socket creation", result);
        goto failed;
    }

    result = zsock_setsockopt(socket_fd, ZSOCK_SOL_TLS,
                              ZSOCK_TLS_SEC_TAG_LIST, tags, sizeof(tags));
    if (result < 0) {
        result = -errno;
        report_error(output, "certificate selection", result);
        goto failed;
    }

    result = zsock_setsockopt(socket_fd, ZSOCK_SOL_TLS,
                              ZSOCK_TLS_PEER_VERIFY,
                              &verify_mode, sizeof(verify_mode));
    if (result < 0) {
        result = -errno;
        report_error(output, "peer verification setup", result);
        goto failed;
    }

    result = zsock_setsockopt(socket_fd, ZSOCK_SOL_TLS,
                              ZSOCK_TLS_HOSTNAME,
                              hostname, strlen(hostname) + 1U);
    if (result < 0) {
        result = -errno;
        report_error(output, "hostname setup", result);
        goto failed;
    }

    /* Time limits apply to I/O, not the TLS connect/handshake timeout. */
    result = zsock_setsockopt(socket_fd, ZSOCK_SOL_SOCKET,
                              ZSOCK_SO_RCVTIMEO, &timeout, sizeof(timeout));
    if (result < 0) {
        result = -errno;
        report_error(output, "receive timeout setup", result);
        goto failed;
    }

    result = zsock_setsockopt(socket_fd, ZSOCK_SOL_SOCKET,
                              ZSOCK_SO_SNDTIMEO, &timeout, sizeof(timeout));
    if (result < 0) {
        result = -errno;
        report_error(output, "send timeout setup", result);
        goto failed;
    }

    result = zsock_connect(socket_fd, addresses->ai_addr, addresses->ai_addrlen);
    if (result < 0) {
        result = -errno;
        report_error(output, "connection / handshake", result);
        goto failed;
    }

    zsock_freeaddrinfo(addresses);
    return socket_fd;

failed:
    if (socket_fd >= 0) {
        zsock_close(socket_fd);
    }
    zsock_freeaddrinfo(addresses);
    return result;
}

int tls_transport_send_all(int socket_fd, const char *data, size_t length)
{
    size_t offset = 0;

    if (data == NULL) {
        return -EINVAL;
    }

    while (offset < length) {
        int written = zsock_send(socket_fd, data + offset, length - offset, 0);

        if (written < 0) {
            return -errno;
        }
        if (written == 0) {
            return -EIO;
        }
        offset += (size_t)written;
    }
    return 0;
}

int tls_transport_http_status(int socket_fd, int *status_code)
{
    char line[192];
    size_t used = 0;

    if (status_code == NULL) {
        return -EINVAL;
    }

    /* The first recv() may contain only part of the HTTP status line. */
    while (used < sizeof(line) - 1U) {
        int count = zsock_recv(socket_fd, line + used,
                               sizeof(line) - 1U - used, 0);
        if (count < 0) {
            return -errno;
        }
        if (count == 0) {
            return -ECONNRESET;
        }
        used += (size_t)count;
        line[used] = '\0';

        if (strchr(line, '\n') != NULL) {
            break;
        }
    }

    if (strchr(line, '\n') == NULL ||
        sscanf(line, "HTTP/%*u.%*u %d", status_code) != 1 ||
        *status_code < 100 || *status_code > 599) {
        return -EPROTO;
    }

    return 0;
}
