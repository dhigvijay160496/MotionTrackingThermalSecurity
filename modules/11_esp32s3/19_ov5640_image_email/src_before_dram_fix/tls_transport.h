#ifndef TLS_TRANSPORT_H
#define TLS_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

typedef void (*tls_output_t)(const char *message);

/*
 * Open a TLS 1.2 socket using a specific trusted root certificate.
 * Hostname verification and peer certificate verification are mandatory.
 * Returns a socket descriptor (>= 0), or a negative errno value.
 * The caller owns the socket and must call zsock_close() when finished.
 */
int tls_transport_open(const char *hostname, int ca_tag,
                       const uint8_t *ca_der, size_t ca_length,
                       tls_output_t output);

/* Returns zero if every byte was sent; negative errno otherwise. */
int tls_transport_send_all(int socket_fd, const char *data, size_t length);

/* Read enough of the first HTTP response to obtain its status line. */
int tls_transport_http_status(int socket_fd, int *status_code);

#endif
