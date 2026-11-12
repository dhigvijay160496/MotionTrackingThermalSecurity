
#ifndef GMAIL_CLIENT_H
#define GMAIL_CLIENT_H

typedef void (*gmail_output_t)(const char *message);

/*
 * Returns:
 *  1  = Google returned a redirect; check email
 * <0  = Error
 */
int gmail_send_test(gmail_output_t output);
int gmail_send_image(gmail_output_t output);
#endif
