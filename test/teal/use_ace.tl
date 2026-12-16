-- Checked only (make teal-check), never run: every ace call with the right types.
local ace = require("ace")

for _, p in ipairs(ace.ps()) do print(p.pid, p.parent, p.pgid, p.name, p.state, p.exit_code, p.mem_psram, p.mem_fast, p.threads) end
local mi = ace.mem_info()
print(mi.internal.total, mi.psram.free, mi.psram.largest, mi.psram.min_free)
local ct = ace.cpu_times()
print(ct.busy[1], ct.total[2])
local c: number = ace.temperature()
print(c)
if false then ace.kshell(); ace.reboot(); ace.halt() end
print(ace.tty_is_shown(1), ace.gpu_terminal_mode())
for _, m in ipairs(ace.mounts()) do print(m.path, m.slot, m.type, m.size, m.free, m.read_only) end
print(ace.mount(), ace.eject(true), ace.open_files(), ace.format(), ace.sd_present())
for _, pt in ipairs(ace.partitions()) do print(pt.slot, pt.type, pt.start, pt.count, pt.skip) end
local sd = ace.sd_info()
print(sd.type, sd.sectors, sd.size, sd.freq_khz, sd.manufacturer, sd.oem, sd.name, sd.revision, sd.serial, sd.year, sd.month)
print(ace.path_resolve("/sd", "../sys"))
print(ace.config_has("a", "b"), ace.config_get("a", "b", "d"), ace.config_set("a", "b", "c"), ace.config_unset("a", "b"))
for _, e in ipairs(ace.config_entries()) do print(e.section, e.key, e.value, e.from_sd) end
ace.wifi_connect("ssid", "pw"); ace.wifi_on(); ace.wifi_off(); ace.wifi_forget()
for _, ap in ipairs(ace.wifi_scan()) do print(ap.ssid, ap.rssi, ap.channel, ap.secured) end
local ws = ace.wifi_status()
print(ws.state, ws.ssid, ws.mac, ws.last_error, ws.rssi, ws.channel, ws.ip, ws.netmask, ws.gateway, ws.dns)
ace.ntp_sync()
local ns = ace.ntp_status()
print(ns.state, ns.server, ns.utc_offset, ns.interval, ns.last_sync, ns.last_step_ms, ns.last_error)
ace.beep()
local vol = ace.audio_volume()
ace.audio_set_volume(vol)
local on = ace.audio_speaker()
ace.audio_set_speaker(not on)
local h = assert(ace.synth_play("square", 1200, 30, { sustain = 0, decay = 300 }, "high"))
ace.synth_set(h, 300, 30)
ace.synth_release(h)
local fd: integer = ace.pcm_open(22050, 16, 1)
print(fd)
print(ace.i2c_transfer(0x50, "\0", 2, 400000), #ace.i2c_scan())
