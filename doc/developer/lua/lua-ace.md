# The `ace` module

`/sys/lualib/ace.so` gives Lua programs the system's own calls: processes as
`ps` shows them, mounts and the SD card, the terminal on screen, the graphics
card, kshell, the clean shutdown, the settings, Wi-Fi, NTP, audio and the I2C bus.

```lua fragment
local ace = require "ace"
```

Teal: `/sys/lualib/ace.d.tl` declares this module (see [`tl`](../../user/apps/posix/tl.md)).

The standard calls are in the [`posix` module](lua-posix.md). Left out: raw sector
access (`ace_sd_read`, `ace_sd_write`), TLS (use the [`ssl`](lua-ssl.md) module),
the UTF-8 helpers (`ace_utf8_*`; Lua has `utf8`), `ace_malloc_fast` and
`ace_gpu_open` (the graphics card's own protocol; windows are the
[`ui`](lua-ui.md) and `game` modules).

**Errors.** A call that fails returns `nil`, a message and the `errno` number,
as `io.open` does. A call with nothing else to return gives `true`.

Every function has a section in the header page of its area, with its C
prototype and its Lua prototype.

## Processes and the system

- `ace.cpu_times()`, `ace.temperature()`: CPU busy and total time per core (µs), and the chip temperature (°C). See [`ace_cpu_times`](../ace/ace-sys.md#ace_cpu_times).
- `ace.mem_info()`: the heaps (`internal`, `psram`; `total`, `free`, `largest`, `min_free`). See [`ace_mem_info`](../ace/ace-mem.md).
- `ace.mem_parts(memory)`: one memory (`"sram"`, `"psram"`, `"flash"`) split into
  parts, an array of `{name=, bytes=, kind=}` with kind `"used"`, `"fragmented"` or
  `"free"`. See [`ace_mem_parts`](../ace/ace-mem.md#ace_mem_parts).
- `ace.ps()`: the processes. See [`ace_proc_list`](../ace/ace-proc.md#ace_proc_list).
- `ace.kshell()`: enter kshell. See [`ace_kshell`](../ace/ace.md#ace_kshell).
- `ace.reboot()`, `ace.halt()`: the clean shutdown; they return only on an
  error. See [`ace_reboot`](../ace/ace-proc.md#ace_reboot) and [`ace_halt`](../ace/ace-proc.md#ace_halt).

## Terminal and graphics card

- `ace.tty_is_shown([fd])`: [`ace_tty_is_shown`](../ace/ace-tty.md#ace_tty_is_shown).
- `ace.gpu_terminal_mode()`: [`ace_gpu_terminal_mode`](../ace/ace-gpu.md#ace_gpu_terminal_mode).

## Volumes and the SD card

- `ace.mounts()`: [`ace_fs_mounts`](../ace/ace-fs.md#ace_fs_mounts).
- `ace.mount()`: [`ace_fs_mount`](../ace/ace-fs.md#ace_fs_mount).
- `ace.eject([force])`: [`ace_fs_eject`](../ace/ace-fs.md#ace_fs_eject).
- `ace.open_files()`: [`ace_fs_open_files`](../ace/ace-fs.md#ace_fs_open_files).
- `ace.format()`: [`ace_fs_format`](../ace/ace-fs.md#ace_fs_format).
- `ace.partitions()`: [`ace_fs_partitions`](../ace/ace-fs.md#ace_fs_partitions).
- `ace.sd_present()`: [`ace_sd_present`](../ace/ace-sd.md#ace_sd_present).
- `ace.sd_info()`: [`ace_sd_info`](../ace/ace-sd.md#ace_sd_info).

## Paths

- `ace.path_resolve(cwd, path)`: [`ace_path_resolve`](../ace/ace-path.md#ace_path_resolve).

## Settings

- `ace.config_has(section, key)`: [`ace_config_has`](../ace/ace-config.md#ace_config_has).
- `ace.config_get(section, key [, default])`: [`ace_config_get`](../ace/ace-config.md#ace_config_get).
- `ace.config_set(section, key, value)`: [`ace_config_set`](../ace/ace-config.md#ace_config_set).
- `ace.config_unset(section, key)`: [`ace_config_unset`](../ace/ace-config.md#ace_config_unset).
- `ace.config_entries()`: [`ace_config_entry`](../ace/ace-config.md#ace_config_entry).

## Wi-Fi and NTP

- `ace.wifi_connect(ssid [, password])`, `ace.wifi_on()`, `ace.wifi_off()`,
  `ace.wifi_forget()`, `ace.wifi_scan()`, `ace.wifi_status()`: see
  [`ace/wifi.h`](../ace/ace-wifi.md).
- `ace.ntp_sync()`, `ace.ntp_status()`: see [`ace/ntp.h`](../ace/ace-ntp.md).

## Audio

- `ace.beep()`: [`ace_beep`](../ace/ace-audio.md#ace_beep).
- `ace.audio_volume()`, `ace.audio_set_volume(v)`: [`ace_audio_volume`](../ace/ace-audio.md#ace_audio_volume). The volume is an integer 0-100.
- `ace.audio_speaker()`, `ace.audio_set_speaker(on)`: [`ace_audio_speaker`](../ace/ace-audio.md#ace_audio_speaker). `on` must be a boolean.
- `ace.synth_play(wave, hz, level [, env [, prio]])`: [`ace_synth_play`](../ace/ace-audio.md#ace_synth_play), returns the handle. `wave` is `"square"`, `"sine"`, `"triangle"` or `"noise"`; `prio` is `"low"` (default) or `"high"`; `env` is nil (the default envelope) or a table `{attack=, decay=, sustain=, release=}` (ms, ms, 0-100, ms) where a missing field keeps the default (5, 0, 100, 50). An unknown name or a negative field raises an error.
- `ace.synth_set(handle, hz, level)`, `ace.synth_release(handle)`: [`ace_synth_set`](../ace/ace-audio.md#ace_synth_set), [`ace_synth_release`](../ace/ace-audio.md#ace_synth_release).
- `ace.pcm_open(rate, bits, channels)`: [`ace_pcm_open`](../ace/ace-audio.md#ace_pcm_open). Returns the file descriptor as a plain integer: write samples with `posix.write(fd, s)` and close it with `posix.close(fd)`. It is closed when the program ends, not by the garbage collector.

## I2C

- `ace.i2c_transfer(addr, tx [, rxlen [, speed_hz]])`: [`ace_i2c_transfer`](../ace/ace-i2c.md#ace_i2c_transfer). `tx` is a string (`""` for a pure read); returns the `rxlen` bytes read as a string (`""` when `rxlen` is 0 or missing). `speed_hz` 0 or missing means 100 kHz.
- `ace.i2c_scan()`: [`ace_i2c_scan`](../ace/ace-i2c.md#ace_i2c_scan). Returns an array of the addresses that answered.

## Example

A small report: processes and volumes.

```lua
local ace = require "ace"

for _, p in ipairs(ace.ps()) do
  print(string.format("%-4d %-15s %-8s %6d KB", p.pid, p.name, p.state, p.mem_psram // 1024))
end

for _, m in ipairs(ace.mounts()) do
  print(string.format("%-7s %-7s %8d KB free", m.path, m.type, m.free // 1024))
end
```

A falling note, as the C "pew":

```lua fragment
local ace = require "ace"
local posix = require "posix"
local h = assert(ace.synth_play("square", 1200, 30, {sustain = 0, decay = 300}))
for hz = 1200, 300, -100 do
  ace.synth_set(h, hz, 30)
  posix.sleep(0.03)
end
```
