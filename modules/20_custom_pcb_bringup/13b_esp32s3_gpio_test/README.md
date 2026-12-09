# Standalone ESP-IDF GPIO test
No Wi-Fi, PSRAM, camera capture or Gmail. GPIO38 trigger input; GPIO39 ACK output. Each rising edge yields a 500 ms ACK. Camera held in reset and power-down. Use the existing MTS_ESP32S3 Makefile target with APP=20_custom_pcb_bringup/13b_esp32s3_gpio_test. Preserve the separate Zephyr camera application. This is not the final integration firmware.
