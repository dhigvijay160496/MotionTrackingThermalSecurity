#include <stdio.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Firmware heartbeat counter */
uint32_t bringup_counter = 0;

void app_main(void)
{
    printf("\n");
    printf("====================================\n");
    printf("Motion Tracking Thermal Security\n");
    printf("Custom PCB - ESP32-S3 Bring-up\n");
    printf("Firmware initialization successful\n");
    printf("====================================\n");
    fflush(stdout);

    while (1)
    {
        /* Increment heartbeat counter */
        bringup_counter = bringup_counter + 1;

        /* Send heartbeat through UART0 */
        printf("ESP32-S3 running | Counter: %lu\n",
               (unsigned long)bringup_counter);
        fflush(stdout);

        /* Wait one second */
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
