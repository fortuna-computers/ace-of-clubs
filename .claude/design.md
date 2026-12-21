# Ace of Clubs

Ace of Clubs is a homebrew computer: an ESP32-S3 board running a custom OS on FreeRTOS, with a separate Pico 2 video card (the Fortuna Graphics Card). Programs are written in standard C, compiled to native ELF files and loaded from the SD card or the built-in ROM disk (`/sys`).

This file holds the overall ideas and the module index. Each module's details and open questions live in its own file under [modules/](modules/).

## Hardware

The parts, the block diagram and the pinout are in `doc/internals/hardware.md`; the graphics card in `doc/internals/graphics-card.md`. Not decided yet: the external I/O port (I2C and/or SPI). Audio (PCM5102 DAC + NS4168 amp, I2S) is wired but has no driver; its design (beep, synthesizer, PCM, mixer) is in [Audio](modules/kernel/audio.md).

## Architecture

The OS runs on FreeRTOS and has two levels:

- **Kernel**: processes, memory, file system, system calls, IPC, networking, drivers, terminal and the kernel shell (kshell). Each component lives in its own source directory.
- **Built-in applications**, stored in flash with the firmware: the shell, the GUI, the C compiler and an interpreted language.

Boot: the kernel starts `/sys/init` (process 1), which runs the shell `sh` on the serial terminal; kshell is entered on demand (BOOT button, or sh's `kshell`). The final goal is to boot straight into the GUI, which init starts as an application.

Source layout: the kernel (an ESP-IDF project) is in `kernel/`, the programs built into `/sys` in `programs/`, the program SDK in `sdk/`, the board test battery in `test/board/`.

## Modules

### Kernel

| Module | Summary |
| --- | --- |
| [Processes and threads](modules/kernel/processes.md) | Process table on top of FreeRTOS tasks; ELF programs loaded by elf\_loader. |
| [Loader](modules/kernel/loader.md) | Loads program ELF files (Espressif's elf\_loader) and links them to the kernel's exported symbols; programs built with the program SDK (`sdk/`: headers, the ABI symbol list, make and CMake build recipes, an example; `sdk/README.md`). |
| [Memory](modules/kernel/memory.md) | Internal RAM vs. PSRAM, per-process allocation, fast allocator, fault handling. |
| [Open files](modules/kernel/files.md) | File descriptors per process on reference-counted open files (terminal, VFS file, pipe); stdio on fds; current directory. |
| [File system](modules/kernel/filesystem.md) | Unix-style mount points on ESP-IDF VFS (`/sd`, `/sd2`, `/sys`); FAT on the SD card. |
| [System calls](modules/kernel/syscalls.md) | Symbols resolved at load time; ABI stability rules. |
| [IPC](modules/kernel/ipc.md) | Process-to-process messaging: POSIX message queues as fds, named in `/mq` (6.3). |
| [Networking](modules/kernel/networking.md) | Wi-Fi via lwIP, BSD sockets, TLS (mbedTLS), NTP; the network programs (`wifi`, `ping`, `nc`, `telnet`, `fetch`, `gopher`). |
| [Config](modules/kernel/config.md) | Settings as `section.key = value`: `/sys/etc/system.conf` (built-in) under `/sd/etc/system.conf` (the user's); `ace_config_*`, the `config` command. |
| [Clock](modules/kernel/clock.md) | System clock (`time()`) loaded from the DS1307 at boot; asks for the date when it was never set; set over Wi-Fi by NTP. |
| [Terminal and input](modules/kernel/terminal.md) | The TTY (one, on UART0): canonical and raw modes, termios; input routing per video mode. |
| [kshell](modules/kernel/kshell.md) | Built-in kernel monitor: freezes the computer while it runs; emergencies, debugging, temporary feature tests. |
| [Drivers](modules/kernel/drivers.md) | Graphics card, SD card, Wi-Fi, audio DAC, I2C bus, RTC, external I/O. |
| [Audio](modules/kernel/audio.md) | I2S driver, 44.1 kHz mixer task, beep, 16-channel synthesizer, 2 PCM streams, master volume. Driver and mixer built (`kernel/audio/`); beep, synthesizer, PCM and the API not yet. |
| Library (`kernel/lib/`) | Small pure-C helpers shared by modules, no module doc of their own: `utf8.h` (UTF-8 decoding for the line editors). |

### Built-in applications

| Module | Summary |
| --- | --- |
| [Shell](modules/apps/shell.md) | Unix-style shell on the kernel terminal, with PATH lookup. |
| [GUI](modules/apps/gui.md) | X-style separate application with a Windows-style API. |
| [Widget library](modules/apps/ui.md) | `sdk/ui/`: retained-mode widgets over the GUI's client library. |
| [Game library](modules/apps/game.md) | `sdk/game/`: a thin layer over the card protocol for 320x240 games, in a window or full screen, opt-in `ACE_GAME`. |
| [Code editor](modules/apps/code-editor.md) | `sdk/ui/code/`: the code editor widget (highlighting, folding, vi mode), opt-in `ACE_UI_CODE`. |
| [Wi-Fi config app](modules/apps/wificonf.md) | `programs/wificonf/`: window version of `wifi`, opened from the WM's Wi-Fi drop-down. |
| [Games](modules/apps/games.md) | `programs/games/`: small games on the game library (Snake, Drop, Lander, Swarm, Solitaire), in the Start menu's Games submenu (9.4e). |
| [Settings app](modules/apps/settings.md) | `programs/settings/`: pages for the system's settings (background, appearance, date & time, system), in the Start menu. |
| [Service manager](modules/apps/services.md) | `programs/init/` (init_service, init_child, init_ctl) and `sdk/service/`: init supervises the `[services]` of system.conf; the client library talks to it over the queue `/init`. |
| [Calculator](modules/apps/calc.md) | `programs/calc/`: Standard and Programmer calculators; pure C engines plus the window (9.4c). |
| [Synthesizer](modules/apps/synth.md) | `programs/wm/synth/`: plays the kernel synthesizer from the keyboard, with an on-screen piano (11.9). |
| [SDK util library](modules/apps/util.md) | `sdk/util/`: helpers shared by programs (`<net_util.h>`; more in 16.26b), compiled into each program that uses them. |
| [Gopher](modules/apps/gopher.md) | `sdk/gopher/` (URLs, menus, history, fetch) and the GUI browser gopherwin. |
| [Gemini](modules/apps/gemini.md) | `sdk/gemini/` (URLs, gemtext, known hosts, fetch) and the GUI browser gemini (17.19). |
| [SDK HTTP library](modules/apps/http.md) | `sdk/http/`: URLs and HTTP/1.1 (request builder, response parser), and a blocking client, the base of `fetch`. |
| [E-mail](modules/apps/mail.md) | sdk/mail/ (MIME, IMAP, SMTP, compose) and the GUI client mail (17.4). |
| [RSS reader](modules/apps/rss.md) | `sdk/rss/` (RSS, Atom, OPML on the vendored yxml) and the GUI reader rss (17.14). |
| [Guardian news](modules/apps/news.md) | `programs/wm/news/`: Guardian headlines and articles through its JSON API (17.16). |
| [Usenet](modules/apps/usenet.md) | `programs/wm/usenet/`: newsreader (read and post text articles) on `sdk/mail/nntp` (17.20). |
| [Wikipedia](modules/apps/wiki.md) | `programs/wm/wiki/` on the MediaWiki API, the vendored JSON parser `sdk/cjson/` and the shared fetcher `sdk/http/http_fetch` (17.15). |
| [Weather](modules/apps/weather.md) | `programs/wm/weather/`: Open-Meteo forecast for a list of places, with a chart and icons (17.17). |
| [Web browser](modules/apps/web.md) | `programs/wm/web/`: the web browser `web` on `ui_view`'s HTML and `sdk/http` (17.5). |
| [FTP](modules/apps/ftp.md) | `sdk/ftp/` (the FTP client library), the programs `ftp` and `ftpwin`. |
| [Gopher](modules/apps/gopher.md) | `sdk/gopher/` (URLs, menus, history, fetch), shared by the terminal `gopher` and the GUI browser `gopherwin` (17.1). |
| [Gemini](modules/apps/gemini.md) | `sdk/gemini/` (URLs, gemtext, known hosts, fetch) and the GUI browser gemini (17.19). |
| [Images](modules/apps/image.md) | `sdk/stb/` (`stb_image`) and `sdk/image/`: image files to 16-color FVB for the card (17.6). |
| [WAV playback](modules/apps/player.md) | `sdk/wav/` WAV reader, `play` (shell) and `player` (WM music player with spectrum) over the PCM streams (11.10). |
| [I2C GUI app](modules/apps/i2cgui.md) | `programs/i2cgui/`: window version of `i2c`: scan, read and write registers (10.2). |
| [Service manager](modules/apps/services.md) | init's supervised services, `sdk/service/` client library, the `service` command (3.14) and the Settings Services page (9.13). |
| [Notepad](modules/apps/notepad.md) | `programs/notepad/`: plain-text editor after Windows Notepad, in the Start menu (9.4d). |
| [Hex editor](modules/apps/hexedit.md) | `programs/hexedit/` and the `ui_hex` widget: GUI hex editor, opened by the file manager for binary files (9.16). |
| [Pixel editor](modules/apps/pixed.md) | `programs/pixed/`: pixel art editor for FVB images, the card's 16 colors, in the Start menu; opened from the Image Viewer's Edit (9.10). |
| [Image viewer](modules/apps/imgview.md) | `programs/wm/imgview/`: shows PNG/JPEG/GIF/BMP/FVB fitted to its window; the file manager opens images in it (9.26). |
| [File manager](modules/apps/files.md) | `programs/files/`: two-pane file manager (folder tree + list), copy/move/drag, in the Start menu (9.9). |
| [Markdown viewer](modules/apps/mdview.md) | `programs/mdview/`: shows one `.md` file, opened by the file manager; Edit hands it to Notepad (9.11). |
| [IDE](modules/apps/ide.md) | `programs/ide/`: Lua IDE: projects (folders), file tree, tabs (code editor, Markdown, hex), Play in an output pane, settings (9.5). |
| [Help](modules/apps/help.md) | `programs/help/`: the documentation (`/sys/doc/`) with a tree from its README beside the page (9.12). |
| [Markdown view](modules/apps/document.md) | `sdk/md4c/`, `sdk/ui/view/`: md4c and the document model of the Markdown widget (9.2.18). |
| [CP/M emulator](modules/apps/cpm.md) | `programs/sh/cpm/`: `cpm`, CP/M 2.2 on the vendored RunCPM; A: read-only in `/sys/cpm`, B: on the SD (14.26). |
| [CHIP-8 emulator](modules/apps/chip8.md) | `programs/wm/chip8/`: `chip8`, CHIP-8/SUPER-CHIP/XO-CHIP on the game library, ROMs in `/sys/chip8` (14.27). |
| [Frotz](modules/apps/frotz.md) | `programs/wm/frotz/` (window, own Z-machine screen widget), `programs/sh/dfrotz/`, core vendored in `programs/lib/frotz/`; stories in `/sys/zcode` (14.28). |
| [Git client](modules/apps/git.md) | `sdk/libgit2/` (libgit2, vendored) and `git` (`programs/sh/git/`, libgit2's `lg2` front-end) (14.24). |
| [libvterm](modules/apps/vterm.md) | `sdk/vterm/`: VT220/xterm parser and screen model, vendored unchanged. |
| [C compiler](modules/apps/compiler.md) | On-device compiler producing ELF; plan and research. |
| [Interpreted language](modules/apps/interpreter.md) | Lua 5.5 (`/sys/lua`). |
| [coreutils](modules/apps/coreutils.md) | Small tools ported from sbase; ABI audit. |
| [vi](modules/apps/vi.md) | Text editor: neatvi (`/sys/vi`). |

## Open questions (cross-cutting)

Module-specific open questions live in each module's file.

- [x] Directory names for the OS components: `kernel/<module>/` with its public header in `kernel/`; built-in applications are programs in `programs/<name>/` (like Lua), packed into `/sys`. See DECISIONS.md.
- [ ] Which other ESP32 models to support.
