cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(07_vl53l0x)

# Enable AVDD-referenced I2C voltage mode
zephyr_compile_definitions(USE_I2C_2V8)

target_sources(app PRIVATE src/main.c)