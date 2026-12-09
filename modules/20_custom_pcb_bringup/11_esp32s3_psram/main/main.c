
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_psram.h"
#include "esp_heap_caps.h"


/* Allocate 1 MB of external memory for testing */

#define TEST_SIZE (1024 * 1024)
#define TEST_WORDS (TEST_SIZE / sizeof(uint32_t))


uint32_t bringup_counter = 0;


void app_main(void)
{
    uint32_t i;
    uint32_t expected_data;
    uint32_t error_count = 0;

    uint32_t *test_buffer;


    printf("\n");
    printf("====================================\n");
    printf("Motion Tracking Thermal Security\n");
    printf("ESP32-S3 PSRAM Test\n");
    printf("====================================\n");


    /* Check whether PSRAM was initialized */

    if (esp_psram_is_initialized() == false)
    {
        printf("ERROR: PSRAM not initialized\n");
        return;
    }

    printf("PSRAM initialization successful\n");

    printf("PSRAM total size: %zu bytes\n",
           esp_psram_get_size());

    printf("PSRAM free size: %zu bytes\n",
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM));


    /* Allocate memory specifically from PSRAM */

    test_buffer = heap_caps_malloc(
        TEST_SIZE,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (test_buffer == NULL)
    {
        printf("ERROR: PSRAM allocation failed\n");
        return;
    }

    printf("Allocated 1 MB of PSRAM\n");


    /* Write a known data pattern */

    printf("Writing test pattern...\n");

    for (i = 0; i < TEST_WORDS; i++)
    {
        test_buffer[i] = i ^ 0xA5A5A5A5;
    }


    /* Read back and verify every word */

    printf("Verifying test pattern...\n");

    for (i = 0; i < TEST_WORDS; i++)
    {
        expected_data = i ^ 0xA5A5A5A5;

        if (test_buffer[i] != expected_data)
        {
            error_count++;
        }
    }


    /* Display final test result */

    printf("Words tested: %lu\n",
           (unsigned long)TEST_WORDS);

    printf("Memory errors: %lu\n",
           (unsigned long)error_count);

    if (error_count == 0)
    {
        printf("PSRAM TEST PASSED\n");
    }
    else
    {
        printf("PSRAM TEST FAILED\n");
    }


    /* Release allocated memory */

    heap_caps_free(test_buffer);


    /* Continue heartbeat */

    while (1)
    {
        bringup_counter++;

        printf("ESP32-S3 running | Counter: %lu\n",
               (unsigned long)bringup_counter);

        fflush(stdout);

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
