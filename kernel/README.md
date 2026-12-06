# Ace of Clubs firmware

The OS for the Ace of Clubs main board (see [.claude/design.md](../.claude/design.md)),
built with ESP-IDF. For now it boots, starts the TTY driver and runs kshell,
the kernel shell, on the serial terminal. Implemented features are listed in
[doc/FEATURES.md](../doc/FEATURES.md).

Target: **ESP32-S3-DevKitC N16R8** (16 MB flash, 8 MB octal PSRAM). The ESP-IDF
components the design needs (FAT/SD, SPI, I2S, I2C, Wi-Fi, ...) are already
linked; see `main/CMakeLists.txt`.

## Layout

| Path | What |
|------|------|
| `main/` | `app_main()`: boots the kernel; its `CMakeLists.txt` builds the whole firmware as one ESP-IDF component, `rom.cmake` the ROM disk from `../programs/` |
| `*.h` | public interfaces of the kernel modules (`#include "fs.h"`) |
| `<module>/` | a module's sources and private headers; host tests in `test/` |
| `drivers/*.h` | public interfaces of the hardware drivers (`#include "drivers/tty.h"`) |
| `drivers/<driver>/` | a driver's sources and private headers |
| `drivers/tty/` | the TTY driver: the kernel's terminal |
| `kshell/` | kshell, the kernel shell (memory monitor, memory map) |
| `tools/` | bench scripts (`kshell-drive.sh`, `netlist.py`) |

The programs on the ROM disk (`init`, `sh`, `vi`, `lua`, sbase's tools, the
test programs) are in `../programs/`; the program SDK is in `../sdk/`.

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
Turn it off in `make menuconfig` → Ace of Clubs TTY.

UART0's pins also go to the video card (Fortuna Graphics Card), its terminal
in serial-terminal mode:

| ESP32-S3 DevKit    | Video card |
|--------------------|------------|
| GPIO43 (U0TXD)     | RX         |
| GPIO44 (U0RXD)     | TX         |
| GND                | GND        |

These pins are shared with the USB-serial bridge. The ESP32's output
(GPIO43) reaches both. Its input (GPIO44) has two transmitters, the card and
the bridge, and a UART transmitter drives its line all the time (high when
idle): type from only one side at a time.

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

`make` targets that need ESP-IDF (everything except `serial`, `test`, `clean`
and `distclean`) stop with a reminder if the environment is not loaded. The
scripts must be *sourced*, not executed. If ESP-IDF lives somewhere else, set
`IDF_PATH` before sourcing `load-esp32.sh`.

## Usage

Load the environment first (`source load-esp32.sh`, see above).

```sh
make            # build
make check      # verify the Pi can talk to the chip (reads its ID)
make test       # host unit tests (no board, no ESP-IDF needed)
make bear       # compile_commands.json for clangd (firmware + host tests)
make flash      # program over the USB port
make serial     # the computer's terminal, on the UART port (Ctrl-A Ctrl-X to exit)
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
