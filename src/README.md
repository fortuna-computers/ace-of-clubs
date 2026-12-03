# Fortuna 7 firmware

The OS for the Fortuna 7 main board (see [doc/design.md](../doc/design.md)),
built with ESP-IDF. For now it boots, starts the TTY driver and echoes each
line typed on the serial terminal. How to use the terminal is in the user
manual: [manual/terminal.md](../manual/terminal.md).

Target: **ESP32-S3-DevKitC N16R8** (16 MB flash, 8 MB octal PSRAM). The ESP-IDF
components the design needs (FAT/SD, SPI, I2S, I2C, Wi-Fi, ...) are already
linked; see `main/CMakeLists.txt`.

## Layout

| Path | What |
|------|------|
| `main/` | `app_main()`: boots the kernel |
| `kernel/<module>/` | one ESP-IDF component per kernel module (public headers in `include/`, host tests in `test/`) |
| `kernel/tty/` | the TTY driver: the kernel's terminal |

## Wiring

The DevKit has two USB ports; plug both into the Pi:

| DevKit port | Chip side | Used for |
|-------------|-----------|----------|
| **USB** | native USB-Serial-JTAG | flashing, reset, debug console (`printf`, ESP-IDF logs, panics): `make monitor` |
| **UART** | UART0 through a USB-serial bridge, **115200 8N1** | the computer's serial terminal: `make serial` |

The boot ROM prints a few lines on UART0 at reset; the firmware clears the
screen right after.

Everything the terminal sends and receives is also logged on the debug
console, as escaped text (`tty0 < "hi\r"` in, `tty0 > "hi\r\n"` out).
Turn it off in `make menuconfig` → Fortuna 7 TTY.

To use `make uart` instead of the UART port, wire UART0 to the Pi's UART
(`/dev/serial0`):

| ESP32-S3 DevKit    | Raspberry Pi          |
|--------------------|-----------------------|
| GPIO43 (U0TXD)     | GPIO15 (RXD) / pin 10 |
| GPIO44 (U0RXD)     | GPIO14 (TXD) / pin 8  |
| GND                | GND                   |

These pins are shared with the USB-serial bridge. A UART transmitter drives
its line all the time (high when idle), so the Pi's TXD on GPIO44 blocks
typing through the UART USB port: input from `make serial` only gets through
with the Pi's pin floated (`pinctrl set 14 ip`; back with `pinctrl set 14 a5`)
or the wire removed. Output (GPIO43) can go to both at once.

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

The user needs to be in the `dialout` group to use the serial ports.

The Makefile finds both ports by their stable names in `/dev/serial/by-id`:
`PORT` is the chip's native USB (falls back to `/dev/ttyACM0`), `UART_PORT` the
CP210x, CH340/CH343 or FTDI bridge (falls back to `/dev/ttyUSB0`), so it keeps
working with other boards (e.g. a Pico) connected. To choose explicitly:
`make flash PORT=/dev/ttyACM1 UART_PORT=/dev/ttyUSB1`.

Loading the ESP-IDF environment takes a while (~10 s), so it is done once per
shell, not by every `make` command:

```sh
source load-esp32.sh      # once per shell; takes a few seconds
make flash                # ... as many commands as you like
source unload-esp32.sh    # optional: restore the shell's previous environment
```

`make` targets that need ESP-IDF (everything except `serial`, `uart`, `test`,
`clean` and `distclean`) stop with a reminder if the environment is not loaded. The
scripts must be *sourced*, not executed. If ESP-IDF lives somewhere else, set
`IDF_PATH` before sourcing `load-esp32.sh`.

## Usage

Load the environment first (`source load-esp32.sh`, see above).

```sh
make            # build
make check      # verify the Pi can talk to the chip (reads its ID)
make test       # host unit tests (no board, no ESP-IDF needed)
make flash      # program over the USB port
make serial     # the computer's terminal, on the UART port (Ctrl-A Ctrl-X to exit)
make uart       # the computer's terminal, on the Pi's UART pins (see Wiring)
make monitor    # debug console on the USB port, decodes crash backtraces (Ctrl-] to exit)
make run        # flash + monitor
make menuconfig # change the ESP-IDF configuration
make size       # memory usage
make reset      # restart the firmware (nothing is written)
make erase      # erase the whole flash
```

## Configuration

Settings live in `sdkconfig.defaults` (flash size, PSRAM, console). The
generated `build/esp32s3/sdkconfig` is not versioned; after editing
`sdkconfig.defaults`, run `make clean` so it is regenerated.
