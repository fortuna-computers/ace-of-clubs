# Ace of Clubs: features

What the computer has and does today. Details are in [`doc/`](doc/README.md).

## Hardware

- **CPU board**: ESP32-S3-DevKitC-1 N16R8: two Xtensa cores at 240 MHz, 512 KB internal RAM, 8 MB octal PSRAM, 16 MB flash, Wi-Fi.
- **Graphics card**: a separate Raspberry Pi Pico 2 card ([fortuna-graphics-card](https://github.com/fortuna-computers/fortuna-graphics-card)), linked over SPI plus IRQ, BUSY, RESYNC and BEEP lines:
  - 16-color VGA output at 640x480.
  - Terminal mode (VT220/xterm-style) and GUI mode (drawing commands, fonts, images, windows, events).
  - Single or double-buffered framebuffer, VSync swap, screenshots read back.
  - USB keyboard and mouse through a 4-port USB hub.
- **Storage**: microSD card over SPI, with card detect.
- **Real-time clock**: DS1307 on I2C with a coin cell; the time survives power-off.
- **I2C bus** open for extra devices.
- **Audio**: I2S to a PCM5102 DAC (headphone jack) and an NS4168 amplifier (speaker, switchable), playing at the same time; a hardware beep line from the graphics card.
- **Two USB-C ports**: the UART terminal (CH340) and the native USB debug console.
- **BOOT button** enters the kernel monitor (kshell); on-board RGB LED.

## Kernel

- Custom Unix-like OS on FreeRTOS (ESP-IDF v6.1.1).
- **Processes**: programs are standard C compiled to ELF, loaded into PSRAM and linked at load time against the system call table; each process has its own memory, 32 file descriptors, environment and current directory.
- **Threads** (pthreads and C11 threads), spawn and wait, kill, signals; blocking calls are killable (Ctrl-C reaches sleeping programs).
- **Resource tracking**: everything a process owns (memory, descriptors, threads, queues, sockets, TLS sessions) is freed when it ends, however it ends; a CPU fault in a program ends only that process.
- **Shared libraries** loaded from `/sys/lib`, and `dlopen`.
- **Unified descriptors**: terminals, files, pipes, pseudo-terminals, directories, sockets and message queues all work with `read`, `write`, `close` and `poll`.
- **File systems** in one tree:
  - `/sys`: read-only ROM disk in flash, with transparently compressed files.
  - `/sd`, `/sd2`, ...: FAT partitions on the SD card.
  - `/tmp`: optional RAM drive in PSRAM.
  - `/mq`: POSIX message queues.
- **IPC**: pipes, pseudo-terminals, POSIX message queues.
- **Networking**: Wi-Fi, lwIP BSD sockets (24), DNS lookup, NTP, kernel TLS 1.2/1.3 (mbedTLS, 12 sessions) that upgrades a socket in place.
- **Audio mixer**: sums the sound sources, master volume, limiter, I2S output.
- **Terminals**: UART terminal, pseudo-terminals, termios and window size.
- **System clock** from the DS1307, time zone setting, NTP sync.
- **Settings** in `system.conf`.
- **Services** managed by `init` and the service manager.
- **kshell**: a stop-the-world monitor (BOOT button or `kshell`) to inspect processes, memory and devices.
- **Graphics passthrough**: programs open the card and send command bytes; the window manager owns it in GUI mode.
- **POSIX-ish C library** for programs: stdio, stdlib, string, math, unistd, fcntl, stat, dirent, time, setjmp, signal, locale, wchar, pwd/grp, spawn/wait, poll/select, termios, pty, pthread, threads, mqueue, dlfcn, sockets, netdb, utsname; plus the `ace_*` headers (audio, config, fs, gpu, i2c, mem, ntp, path, proc, sd, sys, tls, tty, utf8, wifi).

## Program SDK and libraries

- SDK with make and CMake; the ABI is a list of exported names (`sdk/symbols.txt`).
- GUI: window manager client, widget library `ui` (widgets, fonts, themes, terminal widget, code editor widget, document view for Markdown and HTML with pictures and forms, laid out on a worker thread).
- Game library (C and Lua), with sound.
- Lua 5.5 with C modules (`posix`, `ace`, `socket`, `ssl`, `ui`) and Teal.
- Networking: HTTP/1.1 and URLs, mail (MIME, IMAP), FTP, Gopher, Gemini, feeds (RSS, RDF, Atom), network helpers.
- Media: images (PNG, JPEG, GIF, BMP, FVB), WAV, MP3, MOD, XM, FVF fonts.
- Others: zlib, libgit2, libvterm, md4c, regex, Monocypher, cJSON.
- Example programs, a GUI demo and a game tutorial.

## Applications

### Shell and system

- `init` (starts the session: shell or window manager) and `service`.
- `sh`: line editor, pipes, fd redirections, aliases, `.shrc`.
- The Unix tools (sbase), `gzip`/`gunzip`, `vi`.
- `lua` and `tl` (Teal).
- System: `config`, `ps`, `kill`, `memwatch`, `halt`, `reboot`, `ramdisk`, `mq`, `i2c`, `screenshot`.
- Network: `wifi`, `ntp`, `host`, `ping`, `nc`, `fetch`, `ftp`, `gopher`, `telnet`, `telnetd`, `ssh`, `sshd`, `httpd`, `git`.
- Audio: `beep`, `play` (WAV, MP3, MOD), `volume`.
- Emulators: `cpm` (CP/M 2.2, with software on ROM drives A: to D:), `dfrotz` (Z-machine text adventures).

### Desktop (window manager)

- Menu bar, Start menu, virtual desktops, Alt+Tab, full-screen programs, screen savers (`starfield`), themes.
- **System**: Terminal, Settings, Wi-Fi configuration, File Manager, Help (the documentation, offline), I2C Bus.
- **Editing and development**: Notepad, IDE (edit and run projects, with Git), Hex Editor, Markdown viewer.
- **Graphics**: Image Viewer, Pixel Editor (16-color FVB).
- **Sound**: Player (WAV, MP3, MOD), Synthesizer.
- **Tools**: Calculator (standard and programmer).
- **Internet**: Web browser (http and https), Mail (IMAP), Usenet (NNTP), Gemini, Gopher, FTP, Wikipedia, RSS reader, News (the Guardian), Weather (Open-Meteo).
- **Emulators and games**: Frotz (Z-code), CHIP-8 (CHIP-8, SUPER-CHIP, XO-CHIP), Lua game runner.
- **Games**: Snake, Drop, Lander, Swarm, Solitaire.
