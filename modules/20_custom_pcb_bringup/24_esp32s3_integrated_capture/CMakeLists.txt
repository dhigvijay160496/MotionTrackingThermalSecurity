cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(24_esp32s3_integrated_capture)

target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/config)

target_sources(app PRIVATE
    src/main.c
    src/diagnostic_led.c
    src/wifi_manager.c
    src/time_sync.c
    src/tls_transport.c
    src/https_client.c
    src/image_data.c
    src/image_base64.c
    src/gmail_client.c
    src/pipeline_events.c
    src/network_thread.c
    src/supervisor_thread.c
    src/camera_probe.c
    src/camera_capture.c
    src/camera_jpeg.c
    src/capture_thread.c
)
