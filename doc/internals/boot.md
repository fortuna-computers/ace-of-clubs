# Boot sequence

1. **ROM and bootloader.** The ESP32-S3's ROM loads ESP-IDF's second-stage
   bootloader, which loads the application from the `factory` partition (see
   [Memory](memory.md) for the flash layout) and starts FreeRTOS. The bootloader's
   lines are the first thing on the UART.
2. **`app_main`** (`kernel/main/main.c`) runs these steps in order. A failing step
   prints a message on the terminal (details on the debug console) and the boot
   goes on; only `init` failing enters kshell.

   | Step | What |
   |---|---|
   | terminal | `tty_init`: the UART terminal (tty0), and kshell's second one |
   | graphics card | `gpu_init` (the bus and pins), `gfx_init`: the card is put in terminal mode, so it shows the UART terminal. A missing card is no error |
   | screen | clear it, hiding the boot ROM's lines |
   | clock | `i2c_init`, `ds1307_init`, `clock_load`: the system clock is set from the clock chip. If the chip was never set, the date and time are asked |
   | audio output | `i2s_out_init`: the I2S output starts (silence) and the speaker turns on |
   | file systems | `fs_mount_root` (`/`), `fs_mount_rom` (`/sys`), `ipc_init` (`/mq`) |
   | SD card | `sd_init`; if a card is present, `fs_mount_sd` mounts `/sd`, `/sd2`... Booting without a card is fine. Then the settings kept on the card apply: `clock.utc_offset` and `gpu.clock_khz` |
   | mixer | `audio_init`, after the SD card: reads the saved volume and speaker (`/sd/var/volume`, `/sd/var/speaker`) and starts the mixer task |
   | network | `net_init`: Wi-Fi starts, using the settings from the card; connecting goes on in the background |
   | processes | `proc_init`, `kshell_init` (the kshell task and the BOOT button) |
   | test mode | when it is on, a line says so: `/sd/etc/system.conf` is ignored and the session is `sh` ([kshell](../user/kshell.md)) |
   | `init` | `proc_spawn_file("/sys/init")` becomes process 1 |

3. **`init`** (`programs/init/`) sets `PATH` and `HOME`, starts `sh` on the
   terminal, and, when `init.session` is `wm`, the window manager. Each start is in
   `$HOME` (falling back to `/`). It restarts them when they end (see [init](../user/apps/shell/init.md)).
4. **`sh`** runs `$HOME/.shrc` and shows the prompt.

If `/sys/init` cannot start, the kernel enters [kshell](../user/kshell.md): the
computer is still usable from it.
