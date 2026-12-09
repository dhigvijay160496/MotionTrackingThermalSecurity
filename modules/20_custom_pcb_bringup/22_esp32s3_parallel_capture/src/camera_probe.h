#ifndef CAMERA_PROBE_H
#define CAMERA_PROBE_H

typedef void (*camera_probe_output_t)(const char *message);

int camera_probe_id(camera_probe_output_t output);

int camera_probe_video(camera_probe_output_t output);

#endif