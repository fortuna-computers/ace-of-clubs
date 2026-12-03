# Fortuna 7 firmware

The OS for the Fortuna 7 main board (see [doc/design.md](../doc/design.md)),
built with ESP-IDF. For now it prints `Hello World!` on the console UART.

Target: **ESP32-S3-DevKitC N16R8** (16 MB flash, 8 MB octal PSRAM), console
UART0 at **115200 8N1**. The ESP-IDF components the design needs (FAT/SD,
SPI, I2S, I2C, Wi-Fi, ...) are already linked; see `main/CMakeLists.txt`.

## Wiring

Only the DevKit's **UART** USB port (not the one marked USB), plugged into the
Pi. Its USB-serial bridge carries both flashing and the console, and its
DTR/RTS lines put the chip into the bootloader automatically.

| ESP32-S3 DevKit | Raspberry Pi |
|-----------------|--------------|
| UART USB port   | any USB port |

To use `make uart` instead, wire the console UART to the Pi's UART
(`/dev/serial0`):

| ESP32-S3 DevKit    | Raspberry Pi          |
|--------------------|-----------------------|
| GPIO43 (U0TXD)     | GPIO15 (RXD) / pin 10 |
| GPIO44 (U0RXD)     | GPIO14 (TXD) / pin 8  |
| GND                | GND                   |

These pins are shared with the USB-serial bridge, so while the USB cable is
connected, only listen: don't type into the terminal on both sides at once.

## One-time Pi setup

Install ESP-IDF (the official SDK and toolchain) in `~/esp/esp-idf`:

```sh
sudo apt install git wget flex bison gperf python3 python3-pip python3-venv \
                 cmake ninja-build ccache libffi-dev libssl-dev dfu-util libusb-1.0-0
mkdir -p ~/esp && cd ~/esp
git clone -b v6.1.1 --recursive --depth 1 --shallow-submodules \
    https://github.com/espressif/esp-idf.git
cd esp-idf && ./install.sh all     # or e.g. ./install.sh esp32,esp32s3
```

The user needs to be in the `dialout` group to use `/dev/ttyUSB0`.

The Makefile finds the board by its stable name in `/dev/serial/by-id` (CP210x,
CH340, FTDI bridges and the chips' native USB), falling back to
`/dev/ttyUSB0`, so it keeps working with other boards (e.g. a Pico) connected.
To choose a port explicitly, e.g. with two ESP32 boards: `make flash PORT=/dev/ttyUSB1`.

Loading the ESP-IDF environment takes a while (~10 s), so it is done once per
shell, not by every `make` command:

```sh
source load-esp32.sh      # once per shell; takes a few seconds
make flash                # ... as many commands as you like
source unload-esp32.sh    # optional: restore the shell's previous environment
```

`make` targets that need ESP-IDF (everything except `serial`, `uart`, `clean`
and `distclean`) stop with a reminder if the environment is not loaded. The
scripts must be *sourced*, not executed. If ESP-IDF lives somewhere else, set
`IDF_PATH` before sourcing `load-esp32.sh`.

## Usage

Load the environment first (`source load-esp32.sh`, see above).

```sh
make            # build
make check      # verify the Pi can talk to the chip (reads its ID)
make flash      # program over USB
make serial     # serial terminal on the USB port (Ctrl-A Ctrl-X to exit)
make uart       # serial terminal on the Pi's UART pins (see Wiring)
make run        # flash + USB serial terminal
make monitor    # ESP-IDF monitor, decodes crash backtraces (Ctrl-] to exit)
make menuconfig # change the ESP-IDF configuration
make size       # memory usage
make reset      # restart the firmware (nothing is written)
make erase      # erase the whole flash
```

## Configuration

Settings live in `sdkconfig.defaults` (flash size, PSRAM, console). The
generated `build/esp32s3/sdkconfig` is not versioned; after editing
`sdkconfig.defaults`, run `make clean` so it is regenerated.
