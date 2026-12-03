# ---------------------------------------------------------------------------
# Fortuna 7 firmware (ESP32-S3 N16R8).
#
# The real build system is ESP-IDF (CMake + Ninja, driven by idf.py); this
# Makefile is a thin wrapper so every sample on the bench is used the same way.
#
# First, once per shell:  source load-esp32.sh   (undo: source unload-esp32.sh)
#
#   make             build build/$(TARGET)/fortuna7.bin
#   make check       verify the Pi can talk to the chip (reads its ID, writes nothing)
#   make flash       flash over USB (the board's USB-serial bridge)
#   make serial      serial terminal on the USB port (picocom, Ctrl-A Ctrl-X exits)
#   make uart        serial terminal on the Pi's UART pins (GPIO14/15)
#   make run         flash, then open the USB serial terminal
#   make monitor     ESP-IDF monitor: decodes crash backtraces (Ctrl-] exits)
#   make menuconfig  edit the ESP-IDF configuration for $(TARGET)
#   make size        show memory usage
#   make reset       restart the firmware
#   make erase       erase the whole flash
#   make clean       remove build/$(TARGET)
#   make distclean   remove build/ for all targets
#
# Any variable can be overridden from the command line, e.g.
#   make flash TARGET=esp32s3 PORT=/dev/ttyACM0
# Each target builds in its own directory, so switching chips needs no clean.
# ---------------------------------------------------------------------------

# --- Target ----------------------------------------------------------------
# esp32, esp32s2, esp32s3, esp32c2, esp32c3, esp32c5, esp32c6, esp32h2, esp32p4
TARGET       = esp32s3

# --- Serial port -----------------------------------------------------------
# By default the port is found by its stable name in /dev/serial/by-id, for the
# usual USB-serial bridges (CP210x, CH340, FTDI) and the chip's native USB
# (S3, C3, ...): the first one found, else /dev/ttyUSB0. It does not depend on
# the ttyUSB/ttyACM number. With several boards connected (e.g. a Pico), set
# PORT to force one, e.g. PORT=/dev/ttyUSB1.
PORT_GLOBS   = /dev/serial/by-id/usb-Silicon_Labs_CP210* \
               /dev/serial/by-id/usb-1a86_* \
               /dev/serial/by-id/usb-FTDI_* \
               /dev/serial/by-id/usb-Espressif_*
PORT         = $(or $(firstword $(wildcard $(PORT_GLOBS))),/dev/ttyUSB0)
FLASH_BAUD   = 460800
# Must match CONFIG_ESP_CONSOLE_UART_BAUDRATE in sdkconfig.defaults.
BAUD         = 115200
SERIAL_TERMINAL = picocom -b $(BAUD) $(PORT)

# --- Pi UART ---------------------------------------------------------------
# `make uart` talks to the chip's console UART through the Pi's own UART
# (TXD = GPIO14, RXD = GPIO15), instead of the USB port.
UART_DEV     = /dev/serial0
UART_TERMINAL = picocom -b $(BAUD) $(UART_DEV)

# --- ESP-IDF ---------------------------------------------------------------
# The ESP-IDF environment (idf.py, esptool, the toolchain) is loaded once per
# shell with `source load-esp32.sh`; undo it with `source unload-esp32.sh`.
# The targets that need it stop with a reminder if it is not loaded.
BUILD_DIR    = build/$(TARGET)
# The flash baud rate goes in ESPBAUD, not `-b`: idf.py would also use `-b`
# as the monitor's baud rate.
IDF          = ESPBAUD=$(FLASH_BAUD) idf.py -B $(BUILD_DIR) \
               -D IDF_TARGET=$(TARGET) -D SDKCONFIG=$(BUILD_DIR)/sdkconfig \
               -p $(PORT)

# ---------------------------------------------------------------------------

.DEFAULT_GOAL := all

.PHONY: idf-env all check flash serial uart run monitor menuconfig size reset erase clean distclean

idf-env:
	@command -v idf.py > /dev/null || { \
	    echo "The ESP32 environment is not loaded. Run:  source load-esp32.sh" >&2; exit 1; }

all: idf-env
	$(IDF) build

# Talk to the chip without writing anything: esptool resets it into the
# bootloader and reads the chip type and MAC; fails if there is no answer.
check: idf-env
	esptool -p $(PORT) chip-id

flash: idf-env
	$(IDF) flash

serial:
	$(SERIAL_TERMINAL)

uart:
	$(UART_TERMINAL)

run: flash serial

monitor: idf-env
	$(IDF) monitor

menuconfig: idf-env
	$(IDF) menuconfig

size: idf-env
	$(IDF) size

# Hard reset through the bridge's DTR/RTS lines; nothing is written.
reset: idf-env
	esptool -p $(PORT) --after hard-reset chip-id

erase: idf-env
	$(IDF) erase-flash

clean:
	rm -rf $(BUILD_DIR)

distclean:
	rm -rf build sdkconfig sdkconfig.old
