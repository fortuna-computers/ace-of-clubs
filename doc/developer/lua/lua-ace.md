# The `ace` module

`/sys/lualib/ace.so` gives Lua programs the system's own calls: processes as
`ps` shows them, mounts and the SD card, the terminal on screen, the graphics
card, kshell, the clean shutdown, the settings, Wi-Fi and NTP.

```lua fragment
local ace = require "ace"
```

The standard calls are in the [`posix` module](lua-posix.md). Raw sector access
(`ace_sd_read`, `ace_sd_write`), the I2C bus and TLS (see [`ssl`](lua-ssl.md))
are left out.

**Errors.** A call that fails returns `nil`, a message and the `errno` number,
as `io.open` does. A call with nothing else to return gives `true`.

Every function has a section in the header page of its area, with its C
prototype and its Lua prototype.

## Processes and the system

- `ace.cpu_times()`, `ace.temperature()`: CPU busy and total time per core (µs), and the chip temperature (°C). See [`ace_cpu_times`](../ace/ace-sys.md#ace_cpu_times).
- `ace.mem_info()`: the heaps (`internal`, `psram`; `total`, `free`, `largest`, `min_free`). See [`ace_mem_info`](../ace/ace-mem.md).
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
