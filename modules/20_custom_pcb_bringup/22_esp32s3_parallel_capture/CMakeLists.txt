cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(esp32s3_parallel_capture)

target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/config)

# Early-boot BOD workaround (see src/boot_power.c)
zephyr_ld_options(-Wl,--wrap=ana_reset_config)

target_sources(app PRIVATE
    src/boot_power.c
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
