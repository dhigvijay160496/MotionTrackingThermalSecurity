#ifndef CAMERA_CAPTURE_H
#define CAMERA_CAPTURE_H

typedef void (*camera_capture_output_t)(const char *message);

/* Capture one real RGB565 frame for testing. */
int camera_capture_once(camera_capture_output_t output);

#endif