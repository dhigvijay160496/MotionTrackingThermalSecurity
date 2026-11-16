#ifndef CAMERA_XCLK_H
#define CAMERA_XCLK_H

typedef void (*camera_xclk_output_t)(const char *message);

int camera_xclk_start(camera_xclk_output_t output);

#endif