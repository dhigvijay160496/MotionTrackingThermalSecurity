
#ifndef PIPELINE_EVENTS_H
#define PIPELINE_EVENTS_H

#include <zephyr/kernel.h>

/*
 * Event bits shared between application threads.
 *
 * Camera and network threads will signal the
 * supervisor when their work is completed.
 */

#define EVENT_IMAGE_READY     BIT(0)
#define EVENT_IMAGE_FAILED    BIT(1)

#define EVENT_NETWORK_READY   BIT(2)
#define EVENT_NETWORK_FAILED  BIT(3)

/* Event object defined in pipeline_events.c */
extern struct k_event pipeline_events;

#endif
