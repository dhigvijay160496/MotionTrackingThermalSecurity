#include <stdio.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_err.h"

#define TRIGGER_GPIO GPIO_NUM_38
#define ACK_GPIO GPIO_NUM_39
#define CAMERA_PWDN_GPIO GPIO_NUM_8
#define CAMERA_RESET_GPIO GPIO_NUM_18

void app_main(void)
{
    gpio_config_t config = {0};
    uint32_t trigger_count = 0;
    int previous_level;
    int current_level;

    /* Keep the unused, physically connected camera in reset/power-down. */
    ESP_ERROR_CHECK(gpio_set_level(CAMERA_RESET_GPIO, 0));
    ESP_ERROR_CHECK(gpio_set_level(CAMERA_PWDN_GPIO, 1));
    config.pin_bit_mask = (1ULL << CAMERA_RESET_GPIO) | (1ULL << CAMERA_PWDN_GPIO);
    config.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&config));
    ESP_ERROR_CHECK(gpio_set_level(CAMERA_RESET_GPIO, 0));
    ESP_ERROR_CHECK(gpio_set_level(CAMERA_PWDN_GPIO, 1));

    /* ACK idles LOW. GPIO38 already has an external pull-down. */
    ESP_ERROR_CHECK(gpio_set_level(ACK_GPIO, 0));
    config.pin_bit_mask = 1ULL << ACK_GPIO;
    config.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&config));
    ESP_ERROR_CHECK(gpio_set_level(ACK_GPIO, 0));

    config.pin_bit_mask = 1ULL << TRIGGER_GPIO;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));

    previous_level = gpio_get_level(TRIGGER_GPIO);

    printf("\n====================================\n");
    printf("MTS - MG24 GPIO Trigger Test\n");
    printf("GPIO38 input, GPIO39 acknowledgment\n");
    printf("READY - Waiting for MG24 trigger\n");
    printf("====================================\n");
    fflush(stdout);

    while (1) {
        current_level = gpio_get_level(TRIGGER_GPIO);

        if (current_level == 1 && previous_level == 0) {
            trigger_count++;
            ESP_ERROR_CHECK(gpio_set_level(ACK_GPIO, 1));
            printf("Trigger received: %lu | ACK HIGH\n", (unsigned long)trigger_count);
            fflush(stdout);

            vTaskDelay(pdMS_TO_TICKS(500));

            ESP_ERROR_CHECK(gpio_set_level(ACK_GPIO, 0));
            printf("ACK LOW - Waiting for next trigger\n");
            fflush(stdout);
        }

        previous_level = current_level;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
