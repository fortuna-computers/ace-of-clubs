# Drivers

Part of the kernel. See [design.md](../../design.md) for the overview (including the hardware table).

| Driver | Connection | Notes |
| --- | --- | --- |
| Fortuna Graphics Card | SPI | Separate project (Raspberry Pi Pico 2). Three video modes (serial terminal, user interface, games). Handles keyboard and mouse and does much of the drawing. Its SPI protocol is documented in that project. |
| SD card | SPI (for now) | FAT, see [file system](filesystem.md). |
| Wi-Fi | Built in | See [networking](networking.md). |
| Audio | I2S | PCM5102 DAC (3.5 mm headphone jack) and NS4168 amp (speaker), same output. |
| I2C bus | I2C | One bus for the RTC and programs' devices (`<ace/i2c.h>`). |
| Real-time clock | I2C | DS1307, keeps time while off (coin cell). |
| External I/O port | Not decided; I2C and/or SPI | Connecting other devices. |

## Pins

Board: ESP32-S3 N16R8 DevKitC-1 style. Off-limits: 26–37 (flash and octal PSRAM), 19/20 (native USB, debug console), 43/44 (UART0, TTY), 0/3/45/46 (strapping), 48 (RGB LED).

| Device | Bus | Pins |
| --- | --- | --- |
| SD card (Adafruit microSD SPI or SDIO breakout) | SPI3, GPIO matrix | CLK 4, MISO/DAT0 5, MOSI/CMD 6, CS/DAT3 7, card detect 17 (DAT1/DAT2 not wired) |
| Graphics card | SPI2, IO_MUX (up to 80 MHz) | CS 10, MOSI 11, CLK 12, MISO 13; IRQ 14 (in, low = events), BUSY 18 (in, high = busy), RESYNC 21 (out, low pulse), BEEP 38 (in, pull-down, high = play the bell over the audio output). Not wired yet. |
| Real-time clock (DS1307) | I2C, GPIO matrix | SDA 8, SCL 9 |
| Audio (Lonely Binary I2S kit: PCM5102 DAC + NS4168 amp) | I2S, GPIO matrix | BCK 40, LRCK 41, DIN 42 to both boards; amp CTRL 2 (out, high = speaker on); DAC XSMT to 3.3 V. Not wired yet. |

DAT1/DAT2 are unused in SPI mode and not wired (the breakout pulls them up); 4-bit SDMMC would need two more pins. Card detect (DET) reads high with a card in: the breakout grounds it with no card and pulls it up (4.7 kΩ) with one. The breakout has pull-ups on all card lines.

## SD card driver (`kernel/drivers/sd/`)

- The card as a block device: 512-byte sectors read by number. Interface in `kernel/drivers/sd.h`: `sd_init()` (SPI3 bus and DET pin, at boot; never touches the card), `sd_present()`, `sd_start()` (power up and identify; call again after a card swap; `ESP_ERR_NOT_FOUND` with no card), `sd_info()` (type, size, CID fields, bus clock), `sd_read(sector, buf, count)`, `sd_write(sector, buf, count)`.
- Built on ESP-IDF's `esp_driver_sdspi` (SD commands over SPI) and `sdmmc` (card init, sector reads). The driver owns the pins, the card's lifetime and the checks: reads and writes before `sd_start()` give `ESP_ERR_INVALID_STATE`, past the end `ESP_ERR_INVALID_SIZE`.
- Bus clock 20 MHz (SD default speed). `sd_write()` is used by FatFs (mounts are read-write) and `fs_format_sd()`.
- Checked on the board with a 16 GB SDHC card.

## Graphics card link (`kernel/drivers/gpu/`)

- The byte pipe to the Fortuna Graphics Card, mechanism only: the card's protocol (opcodes, events; `doc/protocol.md` in the fortuna-graphics-card project) belongs to a module above it. Interface in `kernel/drivers/gpu.h`: `gpu_init()` (bus and pins at boot, sends nothing), `gpu_transfer(tx, rx, n)`, `gpu_irq()`, `gpu_busy()`, `gpu_wait_irq(timeout_ms)`, `gpu_resync()`, `gpu_set_clock(khz)`, `gpu_clock()`.
- At boot `main.c` sets up the link first thing (before any terminal text) and, unless BUSY is high (no card), pulses RESYNC and sends the mode switch to terminal mode (`01 00`), then waits 100 ms for the card's terminal to start: the card may still be in graphics mode, where the UART terminal doesn't show. These protocol bytes move to the gpu protocol module (9.0.1).
- SPI2 master, mode 3 (the card's SPI block needs it), 1200 kHz at boot (the Pico 2's advertised maximum; the protocol module can change it after the info query). Built on ESP-IDF's `esp_driver_spi`; `SPICOMMON_BUSFLAG_IOMUX_PINS` makes setup fail rather than fall back to the GPIO matrix.
- Full duplex: every byte sent brings one back (the card's event stream, `0xFF` = idle). `tx` NULL sends `0xFF` no-ops; `rx` NULL drops the reply.
- BUSY is flow control, handled in `gpu_transfer()`: the card raises it at ~75% of its 8 KB receive queue, so the transfer goes in 1 KB chunks (`gpu_flow.c`, plain C, host-tested) and waits for BUSY low before each; 2 s of BUSY gives `ESP_ERR_TIMEOUT`. With no card BUSY reads high (pull-ups), so that is also the "no card" error. Bytes already sent stay sent: resync before going on.
- Waits sleep: IRQ and BUSY falling edges give FreeRTOS semaphores from a GPIO interrupt. One mutex serializes transfers, resync and clock changes.
- kshell `gpu` shows and pokes the link. Checked on the board, with a loopback and with the real card (task 1.1).

## Real-time clock driver (`kernel/drivers/ds1307/`)

- The DS1307 at I2C address `0x68` (`DS1307_I2C_ADDRESS`, refused to programs), 100 kHz (the chip has no fast mode), through the [I2C bus driver](#i2c-bus-driver-kerneldriversi2c). Interface in `kernel/drivers/ds1307.h`: `ds1307_init()` (probe, after `i2c_init()`; `ESP_ERR_NOT_FOUND` if no chip answers), `ds1307_get(struct tm *)`, `ds1307_set(const struct tm *)`. Mechanism only: the system clock is the [clock](clock.md) module's job.
- Named `ds1307_*`, not `rtc_*`: ESP-IDF already has a global `rtc_init()` (the S3's internal RTC power domain).
- "Never set" = the CH (clock halt) bit is set, which a new chip or a flat coin cell has (registers `80 00 00 01 01 01 00`), or a register holds no valid date; `ds1307_get()` then gives `ESP_ERR_INVALID_STATE` and logs the raw registers.
- The time is read in one 7-byte transfer (the chip latches it at the start, so fields can't tick over midway) and written in one, with CH clear and 24-hour mode; the weekday register is computed from the date. Reading also accepts 12-hour mode.
- `ds1307_regs.c` (BCD registers ↔ `struct tm`, validation, weekday) is plain C, host-tested in `test/`.
- The chip runs on 5 V; its SDA/SCL pull-ups must go to 3.3 V. The ESP32's internal pull-ups are on too, only to keep the lines high with no module.
- Checked on the board.

## I2C bus driver (`kernel/drivers/i2c/`)

Task 10.1 (DECISIONS 2026-12-06, "I2C bus").

- **Kernel interface** `kernel/drivers/i2c.h`, mechanism only (any 7-bit address):
  - `I2C_SPEED_MIN` 10 kHz, `I2C_SPEED_STANDARD` 100 kHz, `I2C_SPEED_MAX` 400 kHz.
  - `i2c_init()`: bus and pins (SDA 8, SCL 9, internal pull-ups on), at boot from `main.c` before `ds1307_init()` ("I2C bus setup failed" on the terminal if it fails); more calls do nothing.
  - `i2c_probe(addr)`: `ESP_OK` if a device ACKs, else `ESP_ERR_NOT_FOUND`.
  - `i2c_transfer(addr, speed_hz, tx, txlen, rx, rxlen)`: write, then read after a repeated start; either length may be 0, not both. `ESP_ERR_NOT_FOUND` no answer or NACK (ESP-IDF reports a NACK as `ESP_ERR_INVALID_RESPONSE`), `ESP_ERR_TIMEOUT`, `ESP_ERR_INVALID_ARG`, `ESP_ERR_INVALID_STATE` without init.
- **Inside**: ESP-IDF `i2c_master`, which ties a device handle to one address and speed: the driver keeps one handle per address, made on first use and remade when a caller asks for another speed. One mutex covers the table and the transaction, so a handle is never removed while in use and calls never interleave. Timeout: twice the time the bits take (9 clocks a byte, plus the address bytes) plus 50 ms; a 1024-byte program transfer at 100 kHz holds the bus ~240 ms at most.
- **Program interface** `sdk/include/ace/i2c.h`, wrappers in `kernel/proc/proc_ace_i2c.c` (the policy the driver leaves out):
  - `ace_i2c_transfer(addr, speed_hz, tx, txlen, rx, rxlen)`, `speed_hz` 0 = 100 kHz; `ace_i2c_scan(found, max)`: addresses 0x08..0x77 that answer, the count returned (may exceed `max`).
  - Limits: `ACE_I2C_ADDR_MIN` 0x08 / `MAX` 0x77 (the standard's reserved ranges refused), `ACE_I2C_SPEED_MIN`/`MAX` (checked equal to the driver's), `ACE_I2C_LEN_MAX` 1024 each way.
  - errno: EINVAL bad address, speed or length; EACCES the kernel's devices (table `kernel_owned[]`: `DS1307_I2C_ADDRESS`); ENXIO no answer or NACK; ETIMEDOUT; ENODEV no bus; EIO other.
  - Machine-wide, like the SD calls: nothing stops two programs driving the same device.
- **`i2c` command** (`programs/i2c/`): `i2c scan` (one hex address per line), `i2c read [-s HZ] ADDR [REG] COUNT` (hex, 16 a line), `i2c write [-s HZ] ADDR BYTE...`; numbers C style (`0x68`). Exit 1 on a bus error, 2 on bad arguments.
- Checked on the board (`test/board/i2c.t`): the DS1307 is the only device, so a successful program transfer is not checked yet. Provisional choices in OPEN_QUESTIONS ("I2C").
- Later: Lua bindings (5.2), the broader external I/O port (10.2).

## Open questions

- [ ] Graphics: who owns the SPI bus in each video mode, and how a game takes it over.
- [ ] Graphics: VSync pin (the card's VGA VSYNC) for frame pacing; not assigned yet.
- [ ] Audio: API for programs, including speaker on/off. (Hardware decided, see DECISIONS.md.)
- [x] Real-time clock chip: DS1307 (see DECISIONS.md).
- [ ] Battery standby with the ESP32's deep sleep (internal RTC timer, wake on main power), for a later custom board. Needs a low-quiescent regulator and a power switch-over; a 32 kHz crystal for accuracy would take GPIO 15/16.
- [ ] External I/O: buses and connector.
