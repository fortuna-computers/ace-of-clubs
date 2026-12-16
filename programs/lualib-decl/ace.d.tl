-- Teal declarations for /sys/lualib/ace.so (doc/developer/lua/lua-ace.md).
-- A call that fails returns nil, message, errno: results are declared as
-- "T, string, integer" (Teal accepts nil for any T), except lists: ipairs(ace.ps())
-- must type-check, so a list function is declared with its list alone.

local record ace
   record Process
      pid: integer
      parent: integer
      pgid: integer
      name: string
      state: string
      exit_code: integer
      mem_psram: integer
      mem_fast: integer
      threads: integer
   end

   record Heap
      total: integer
      free: integer
      largest: integer
      min_free: integer
   end

   record MemInfo
      internal: Heap
      psram: Heap
   end

   -- Microseconds since boot, one entry per core.
   record CpuTimes
      busy: {integer}
      total: {integer}
   end

   record Mount
      path: string
      slot: integer
      type: string
      size: integer
      free: integer
      read_only: boolean
   end

   record Partition
      slot: integer
      type: integer
      start: integer
      count: integer
      skip: string -- nil for a FAT partition that mounts, else why it doesn't
   end

   record SdInfo
      type: string
      sectors: integer
      size: integer
      freq_khz: integer
      manufacturer: integer
      oem: string
      name: string
      revision: integer
      serial: integer
      year: integer
      month: integer
   end

   record ConfigEntry
      section: string
      key: string
      value: string
      from_sd: boolean
   end

   record WifiAp
      ssid: string
      rssi: integer
      channel: integer
      secured: boolean
   end

   record WifiStatus
      state: string -- "off", "idle", "connecting" or "connected"
      ssid: string
      mac: string
      last_error: string
      rssi: integer -- connected only
      channel: integer -- connected only
      ip: string
      netmask: string
      gateway: string
      dns: string
   end

   record NtpStatus
      state: string -- "off", "no_offset", "waiting" or "synced"
      server: string
      utc_offset: integer -- minutes
      interval: integer
      last_sync: integer
      last_step_ms: integer
      last_error: string
   end

   -- Synth envelope (ms, ms, 0-100, ms); a missing field keeps its default.
   record Envelope
      attack: integer
      decay: integer
      sustain: integer
      release: integer
   end

   -- Processes and the system
   ps: function(): {Process}
   mem_info: function(): MemInfo, string, integer
   cpu_times: function(): CpuTimes, string, integer
   temperature: function(): number, string, integer
   kshell: function()
   reboot: function(): nil, string, integer -- returns only on an error
   halt: function(): nil, string, integer -- returns only on an error

   -- Terminal and graphics card
   tty_is_shown: function(fd?: integer): boolean, string, integer
   gpu_terminal_mode: function(): boolean, string, integer

   -- Volumes and the SD card
   mounts: function(): {Mount}
   mount: function(): boolean, string, integer
   eject: function(force?: boolean): boolean, string, integer
   open_files: function(): integer, string, integer
   format: function(): boolean, string, integer
   partitions: function(): {Partition}
   sd_present: function(): boolean
   sd_info: function(): SdInfo, string, integer

   path_resolve: function(cwd: string, path: string): string, string, integer

   -- Settings
   config_has: function(section: string, key: string): boolean, string, integer
   config_get: function(section: string, key: string, default?: string): string, string, integer
   config_set: function(section: string, key: string, value: string): boolean, string, integer
   config_unset: function(section: string, key: string): boolean, string, integer
   config_entries: function(): {ConfigEntry}

   -- Wi-Fi and NTP
   wifi_connect: function(ssid: string, password?: string): boolean, string, integer
   wifi_on: function(): boolean, string, integer
   wifi_off: function(): boolean, string, integer
   wifi_forget: function(): boolean, string, integer
   wifi_scan: function(): {WifiAp}
   wifi_status: function(): WifiStatus, string, integer
   ntp_sync: function(): boolean, string, integer
   ntp_status: function(): NtpStatus, string, integer

   -- Audio
   beep: function(): boolean, string, integer
   audio_volume: function(): integer, string, integer
   audio_set_volume: function(v: integer): boolean, string, integer
   audio_speaker: function(): boolean, string, integer
   audio_set_speaker: function(on: boolean): boolean, string, integer
   -- wave: "square", "sine", "triangle" or "noise"; prio: "low" (default) or "high".
   synth_play: function(wave: string, hz: integer, level: integer, env?: Envelope, prio?: string): integer, string, integer
   synth_set: function(handle: integer, hz: integer, level: integer): boolean, string, integer
   synth_release: function(handle: integer): boolean, string, integer
   -- The fd is a plain integer: use posix.write and posix.close.
   pcm_open: function(rate: integer, bits: integer, channels: integer): integer, string, integer

   -- I2C
   i2c_transfer: function(addr: integer, tx: string, rxlen?: integer, speed_hz?: integer): string, string, integer
   i2c_scan: function(): {integer}
end

return ace
