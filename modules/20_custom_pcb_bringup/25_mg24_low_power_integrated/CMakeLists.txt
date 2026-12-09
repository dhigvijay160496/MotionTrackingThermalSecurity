cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(25_mg24_low_power_integrated)

# Enable AVDD-referenced I2C voltage mode
zephyr_compile_definitions(USE_I2C_2V8)

target_sources(app PRIVATE src/main.c src/sensors.c src/detection.c src/aim.c)

# Fail the target build instead of silently producing a non-PM image.
if(NOT CONFIG_PM OR NOT CONFIG_SILABS_SLEEPTIMER_TIMER OR NOT CONFIG_TICKLESS_KERNEL)
    message(FATAL_ERROR "App 25 requires system PM, Silicon Labs Sleeptimer and tickless kernel")
endif()
