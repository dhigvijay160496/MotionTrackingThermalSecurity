# Custom PCB camera port — source-only build candidate

Original camera application and confirmed Zephyr DMA/DVP drivers are retained.
Drivers are already installed in the user's Zephyr checkout; no driver replacement is included.
Only app.overlay, prj.conf (GPIO support), and network_thread.c (manual first connection) are modified.
Keep the original 80 MHz PSRAM configuration and DVP polarity from the proven Zephyr application.
Copy private config/wifi_config.h and config/gmail_config.h locally from the working development board application or create from examples. Do not commit or share them.
Use the unified Makefile with BOARD_TYPE=MTS_ESP32S3_ZEPHYR. Build first; inspect generated flash layout before programming. Existing ESP-IDF bootloader/partition layout must not be assumed to match Zephyr.
Actual XCLK frequency and reset/power-down levels must be measured on hardware. The cam-clk property alone is not evidence of a measured clock.
