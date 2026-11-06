
# ==============================================
# Zephyr RTOS - EFR32xG24 Development Makefile
# Board: Silicon Labs BRD4187C
# ==============================================


BOARD_TYPE ?= XG24

ifeq ($(BOARD_TYPE),XG24)
    BOARD := xg24_rb4187c
else ifeq ($(BOARD_TYPE),ESP32S3)
    BOARD := esp32s3_devkitc/esp32s3/procpu
else
    $(error Unsupported BOARD_TYPE: $(BOARD_TYPE))
endif

# Active application
APP ?= 01_gpio/01_led_blinky

# Project directories
APP_DIR = modules/$(APP)
ifeq ($(BOARD_TYPE),ESP32S3)
    BUILD_DIR = build/esp32s3_$(notdir $(APP))
else
    BUILD_DIR = build/$(notdir $(APP))
endif

# Windows Zephyr installation
ZEPHYR_HOME = C:/Users/FPGA/zephyrproject
SDK_DIR ?= C:/Users/FPGA/zephyr-sdk-1.0.1

# Tools
WEST = $(ZEPHYR_HOME)/.venv/Scripts/west.exe
PYTHON = $(ZEPHYR_HOME)/.venv/Scripts/python.exe

# SDK environment configuration
export ZEPHYR_SDK_INSTALL_DIR := $(SDK_DIR)

# Serial monitor configuration
COM_PORT ?= COM3
BAUD_RATE ?= 115200

.PHONY: all build rebuild flash monitor clean help

all: build

# Incremental compilation
build:
	"$(WEST)" build -b $(BOARD) -s $(APP_DIR) -d $(BUILD_DIR) -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON

# Full clean compilation
rebuild:
	"$(WEST)" build -b $(BOARD) -s $(APP_DIR) -d $(BUILD_DIR) -p always -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON

# Build and flash firmware
# ESP32-S3 serial flashing speed
FLASH_BAUD ?= 115200

# Build and flash firmware
flash: build
ifeq ($(BOARD_TYPE),ESP32S3)
	"$(WEST)" flash -d $(BUILD_DIR) -r esp32 --esp-device $(COM_PORT) --esp-baud-rate $(FLASH_BAUD)
else
	"$(WEST)" flash -d $(BUILD_DIR) -r jlink
endif

# Open UART console
monitor:
	"$(PYTHON)" -m serial.tools.miniterm $(COM_PORT) $(BAUD_RATE)

# Remove compiled objects while keeping build configuration
clean:
	"$(WEST)" build -d $(BUILD_DIR) -t clean

# Print commands
help:
	@echo Available commands:
	@echo   make build   - Compile application
	@echo   make rebuild - Clean rebuild
	@echo   make flash   - Build and flash firmware
	@echo   make monitor - Open serial terminal
	@echo   make clean   - Clean compiled objects
	@echo   make help    - Show help
