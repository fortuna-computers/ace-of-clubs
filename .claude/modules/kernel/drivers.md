# Drivers

Part of the kernel. See [design.md](../../design.md) for the overview (including the hardware table).

| Driver | Connection | Notes |
| --- | --- | --- |
| Fortuna Graphics Card | SPI | Separate project (Raspberry Pi Pico 2). Three video modes (serial terminal, user interface, games). Handles keyboard and mouse and does much of the drawing. Its SPI protocol is documented in that project. |
| SD card | SPI (for now) | FAT, see [file system](filesystem.md). |
| Wi-Fi | Built in | See [networking](networking.md). |
| Audio | I2S | PCM5102 DAC (3.5 mm headphone jack) and NS4168 amp (speaker), same output. Design in [audio.md](audio.md). |
| I2C bus | I2C | One bus for the RTC and programs' devices (`<ace/i2c.h>`). |
| Real-time clock | I2C | DS1307, keeps time while off (coin cell). |
| External I/O port | Not decided; I2C and/or SPI | Connecting other devices. |

## Pins

The SD card, graphics card and I2C pins (and the block diagram) are in `doc/internals/hardware.md`; the drivers' headers in `doc/internals/drivers/`. Here: what that page leaves out.

Board: ESP32-S3 N16R8 DevKitC-1 style. Off-limits: 26–37 (flash and octal PSRAM), 19/20 (native USB, debug console), 43/44 (UART0, TTY), 0/3/45/46 (strapping), 48 (RGB LED).

| Device | Bus | Pins |
| --- | --- | --- |
| Audio (Lonely Binary I2S kit: PCM5102 DAC + NS4168 amp) | I2S, GPIO matrix | BCK 40, LRCK 41, DIN 42 to both boards; amp CTRL 2 (out, high = speaker on); DAC XSMT to 3.3 V. Wired 2026-12-13 (11.1); driver `i2s_out` (11.2b). |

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

- The DS1307 at I2C address `0x68` (`DS1307_I2C_ADDRESS`, programs read it and write its RAM), 100 kHz (the chip has no fast mode), through the [I2C bus driver](#i2c-bus-driver-kerneldriversi2c). Interface in `kernel/drivers/ds1307.h`: `ds1307_init()` (probe, after `i2c_init()`; `ESP_ERR_NOT_FOUND` if no chip answers), `ds1307_get(struct tm *)`, `ds1307_set(const struct tm *)`. Mechanism only: the system clock is the [clock](clock.md) module's job.
- Named `ds1307_*`, not `rtc_*`: ESP-IDF already has a global `rtc_init()` (the S3's internal RTC power domain).
- "Never set" = the CH (clock halt) bit is set, which a new chip or a flat coin cell has (registers `80 00 00 01 01 01 00`), or a register holds no valid date; `ds1307_get()` then gives `ESP_ERR_INVALID_STATE` and logs the raw registers.
- The time is read in one 7-byte transfer (the chip latches it at the start, so fields can't tick over midway) and written in one, with CH clear and 24-hour mode; the weekday register is computed from the date. Reading also accepts 12-hour mode.
- `ds1307_regs.c` (BCD registers ↔ `struct tm`, validation, weekday) is plain C, host-tested in `test/`.
- The chip runs on 5 V; its SDA/SCL pull-ups must go to 3.3 V. The ESP32's internal pull-ups are on too, only to keep the lines high with no module.
- Checked on the board.

## Temperature sensor driver (`kernel/drivers/temp/`)

- `temp.c`: `temp_read()` (`kernel/drivers/temp.h`) over ESP-IDF's `temperature_sensor` (-10..80 C), installed and enabled on the first read under a mutex, then kept on. Behind `ace_temperature` (`proc_ace.c`, task 9.18a).

## I2S audio output (`kernel/drivers/i2s_out/`)

Task 11.2b (DECISIONS "I2S audio output driver (11.2)"; mono mixdown and 24-bit slots: plan decisions of 2026-12-14, `audio.md`). API in [`drv-i2s_out.md`](../../../doc/internals/drivers/drv-i2s_out.md).

- **Code map.** `kernel/drivers/i2s_out.h` (interface); `i2s_out/i2s_out.c` (channel setup, mono mixdown in 256-frame chunks under a mutex, stats); `kernel/kshell/kshell_audio.c` (`audio`: status, `tone HZ MS`, `speaker on|off`); started in `kernel/main/main.c` after the clock block; board test `test_audio_command` in `test_kshell.py`.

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
  - errno: EINVAL bad address, speed or length; EACCES and the device's EINVAL (too fast) from the `kernel_owned[]` table in `proc_ace_i2c.c`, checked by `proc/proc_i2c_policy.[ch]` (host test); ENXIO no answer or NACK; ETIMEDOUT; ENODEV no bus; EIO other.
  - Machine-wide, like the SD calls: nothing stops two programs driving the same device.
- **`i2c` command** (`programs/sh/i2c/`): `i2c scan` (one hex address per line), `i2c read [-s HZ] ADDR [REG] COUNT` (hex, 16 a line), `i2c write [-s HZ] ADDR BYTE...`; numbers C style (`0x68`). Exit 1 on a bus error, 2 on bad arguments.
- Checked on the board (`test/board/i2c.t`): the DS1307 is the only device; a successful transfer is checked on its RAM (18.20.2). Provisional choices in OPEN_QUESTIONS ("I2C").
- Later: Lua bindings (5.2), the broader external I/O port (10.2).

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-03, Serial ports.** UART0 (DevKit "UART" port, through the USB-serial bridge) is the computer's serial terminal (kshell). the firmware writes it directly with the UART driver (`uart_write_bytes`), not through stdio. The ESP-IDF console (`printf`, boot and `ESP_LOGx` logs, panics) goes to native USB-Serial-JTAG (the "USB" port), which is also used for flashing. Why: debug output never mixes with the terminal. Caveat: the boot ROM still prints a few lines on UART0 at reset; the firmware clears the screen (ANSI) after boot. Silencing the ROM needs a permanent eFuse, so not done.
- **2026-12-03, SPI buses.** The SD card and the graphics card each get their own SPI bus: graphics on SPI2 (its IO_MUX pins 10–13, for up to 80 MHz), SD on SPI3 through the GPIO matrix. Why: no waiting on each other, no risk from SD cards that don't release MISO when deselected, and no bus-ownership problem between video modes and file access.
- **2026-12-03, SD card pins.** Adafruit "microSD SPI or SDIO" breakout on SPI3: CLK 4, MISO/DAT0 5, MOSI/CMD 6, CS/DAT3 7, DAT1 15, DAT2 16, DET 17 (GPIO 10–13 reserved for the graphics card on SPI2). Why: matches the breakout's pin order on the board's left header, avoids flash/PSRAM (26–37), USB (19/20), UART0 (43/44) and strapping pins; DAT1/DAT2 are wired so 4-bit SDMMC later needs no rewiring.
- **2026-12-05, SD DAT1/DAT2 not wired.** Replaces the DAT1 15 / DAT2 16 part of the SD card pins decision; GPIO 15/16 are free. Why: SPI mode doesn't use them and the breakout pulls them up; 4-bit mode may never be needed.
- **2026-12-04, Real-time clock.** DS1307 on I2C (address 0x68): SDA GPIO 8, SCL GPIO 9. Its SDA/SCL pull-ups must go to 3.3 V, not 5 V. Why: 8/9 are free; 12/13 (first proposed) stay with the graphics card's fast IO_MUX SPI2 pins.
- **2026-12-04, DS1307 rather than the ESP32's own RTC.** The ESP32's deep-sleep RTC timer was considered for battery standby: it needs a low-power board (the DevKit's regulator alone draws ~5 mA), drifts without a 32 kHz crystal (which would take GPIO 15/16), and loses the time on every reset or flash. Why: the DS1307 runs years on a coin cell and survives all of that; deep-sleep standby may come later as a power feature.
- **2026-12-04, RTC driver interface.** `drivers/ds1307.h`: `ds1307_init()`, `ds1307_get(struct tm *)` (`ESP_ERR_INVALID_STATE` if never set: CH bit or invalid registers), `ds1307_set(const struct tm *)`. Chip only; it doesn't touch the system clock. Named after the chip because ESP-IDF already has a global `rtc_init()`. Why: mechanism apart from policy; no name clash.
- **2026-12-04, Graphics card link driver `gpu`.** A byte pipe only (`gpu.h`, `kernel/drivers/gpu/`): SPI2 transfers plus the IRQ/BUSY/RESYNC pins; the card's protocol goes in a separate module later. Why: mechanism apart from policy; the pipe can be tested before the protocol exists.
- **2026-12-04, Graphics card side pins.** IRQ GPIO 14, BUSY GPIO 18, RESYNC GPIO 21. Why: free, not strapping/USB/flash pins; 14 and 18 are on the left header with the SPI pins.
- **2026-12-05, BEEP pin.** GPIO 38, from the graphics card: high = play the bell over the audio output. The ESP holds it with its internal pull-down (no resistor on the board). Why: the bell goes through the I2S audio, which only the ESP drives; the pull-down keeps a resetting card silent. Set up by the audio module since 11.3a (`kernel/audio/beep.c`; audio.md "Audio API and beep (11.3a)").
- **2026-12-04, `gpu_transfer()` honors BUSY.** The transfer waits while BUSY is high, checked before every 1 KB chunk, and times out. Why: BUSY is the card's flow control (receive queue ~75% full), so it belongs in the transport like RTS/CTS; callers can't forget it. Andre's choice over leaving it to the protocol layer.
- **2026-12-04, Audio hardware and pins.** Lonely Binary I2S Audio Dev Kit: PCM5102 DAC board (3.5 mm headphone jack) and NS4168 amp board (speaker), both on one I2S output sharing BCK GPIO 40, LRCK GPIO 41, DIN GPIO 42. Amp CTRL on GPIO 2 (high = speaker on, low = off); DAC XSMT to 3.3 V (always unmuted); the DAC board ties SCK/FMT/FLT/DEMP itself. All boards on 3.3 V. The kit's PDM mic is not used. Why: both outputs only listen, so sharing the lines is safe and costs no pins; CTRL on a GPIO lets software silence the speaker when using headphones; 40–42 are free and adjacent on the right header (JTAG pins, unused since debugging goes over native USB).
- **2026-12-05, No parallel link to the graphics card on this board.** The schematic keeps SPI only; parallel/QSPI is for a future board version. Why: only 4 GPIOs are free.
- **2026-12-05, gpu link timings and single IRQ waiter.** BUSY timeout 2 s, 1 KB chunks, 10 µs RESYNC pulse, 100..80000 kHz clock; one task waits on the IRQ (the protocol module's event reader). Why: they work on the board; one reader is the design.
- **2026-12-06, The SD driver serializes transfers.** A mutex around `sd_start`/`sd_read`/`sd_write`: FatFs volumes (one per partition) and programs' raw reads reach the card from several tasks, and a multi-sector transfer is several SPI transactions.
- **2026-12-06, I2C bus (task 10.1) interface.** One I2C bus (SDA 8, SCL 9), shared by kernel drivers and programs. New driver `kernel/drivers/i2c/` with `drivers/i2c.h`: `i2c_init()`, `i2c_probe(addr)`, `i2c_transfer(addr, speed_hz, tx, txlen, rx, rxlen)`, an address on every call (the driver caches ESP-IDF device handles per address and speed); one mutex makes each call one whole transaction. The DS1307 driver stops owning the bus and calls it. Programs get `<ace/i2c.h>`: `ace_i2c_transfer(addr, speed_hz, tx, txlen, rx, rxlen)` (speed per call, 0 = 100 kHz, up to 400 kHz) and `ace_i2c_scan(found, max)`; not a Linux-style `/dev/i2c-0` with ioctls. The kernel's own devices (0x68, the DS1307) are refused to programs with EACCES (the time goes through `clock_settime`). An `i2c` command in `/sys` (`scan`, `read`, `write`). Why: the same pattern as the rest of the ace API; no handles for processes to leak; the clock can't be changed behind the system clock's back. Andre's choices; plan in `.claude/modules/kernel/drivers.md` (I2C bus).
- **2026-12-13, I2S audio output driver (11.2).** `drivers/i2s_out.h` (`kernel/drivers/i2s_out/`), mechanism only, a push interface: `i2s_out_init()`, `i2s_out_write(frames, nframes)` (interleaved 16-bit L,R; blocks until the DMA ring has room), `i2s_out_speaker(bool)` / `i2s_out_speaker_on()` (GPIO 2, the amp's CTRL). Fixed 44.1 kHz, 16-bit stereo; the clocks run from boot and the DMA sends silence when nobody writes (`auto_clear`); speaker on at boot. A permanent kshell `audio` command (status, test tone, speaker) like `gpu`. Why: the mixer (11.2c) is one kernel task that mixes and writes, so a blocking write is the simplest fit and keeps mixing out of interrupts; idle silence comes for free; clocks that never stop avoid the PCM5102's pop. Prefix `i2s_out_` avoids ESP-IDF's `i2s_*` names. Andre's choice (push over a pull callback).
- **2026-12-17, Event ring keeps Exposes (9.25).** The kernel's copy of the card's events (`kernel/gfx/gfx_events.c`) makes room like the card's own queue: it drops the oldest non-Expose first, then a new non-Expose, and an Expose only when the ring holds nothing else (counted and logged apart). The ring grows to 8 KB, the card's default, and moves to PSRAM (internal RAM is tight). Why: the card promises an Expose is never lost, but the old ring dropped the oldest events of any kind, so a fast window drag could lose a root Expose and leave a block of desktop without its pattern (9.25). Plan `plans/gfx-expose-ring.md`.
- **2026-12-21, I2C scan by majority (18.20.1).** (Andre.) ESP-IDF's probe reports "found" for any ending but a NACK or a timeout, so noise can look like a device. `ace_i2c_scan` probes each address up to 5 times and lists it when 3 succeed, which should also stop it missing the clock. Measured first: a phantom that keeps its address points to the wiring and goes to Andre instead of being voted away.
- **2026-12-22, Programs read the DS1307 and write its RAM (18.20.2).** (Andre.) Replaces the "refused to programs with EACCES" part of "I2C bus (task 10.1) interface". Each device the kernel owns has a table row: speed limit and writable register range. For 0x68: any transfer that sends 0 or 1 bytes (a read) is allowed. A write is allowed only if it stays within 0x08-0x3F, the chip's 56 bytes of battery-backed RAM; anything that touches 0x00-0x07 or would wrap past 0x3F is EACCES. Faster than 100 kHz is EINVAL. The RAM is shared by all programs, unmanaged and unused by the kernel. No API change. Why: reading the time registers is harmless (the kernel resets the pointer on every read, and each call is one transaction), and the RAM is free storage. Writes to the time stay with `clock_settime` so the system clock stays the master. Above 100 kHz, a RAM write could land on a time register. Plan `plans/i2c-clock-read.md`.

## Open questions

- [ ] Graphics: who owns the SPI bus in each video mode, and how a game takes it over.
- [ ] Graphics: VSync pin (the card's VGA VSYNC) for frame pacing; not assigned yet.
- [ ] Audio: API for programs, including speaker on/off; XSMT on a GPIO; headphone detect. See [audio.md](audio.md), Open questions.
- [x] Real-time clock chip: DS1307 (see DECISIONS.md).
- [ ] Battery standby with the ESP32's deep sleep (internal RTC timer, wake on main power), for a later custom board. Needs a low-quiescent regulator and a power switch-over; a 32 kHz crystal for accuracy would take GPIO 15/16.
- [ ] External I/O: buses and connector.