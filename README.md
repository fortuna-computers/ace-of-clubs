# Ace of Clubs

Ace of Clubs is a homemade computer I designed based on an ESP32-S3. It includes a custom operating system that runs in the firmware.

![Ace of Clubs running on a monitor](img/ace-of-clubs-monitor.jpg)

![Ace of Clubs board](img/ace-of-clubs.jpg)

## Parts

| Part | What |
|------|------|
| **Hardware** | Powered by 5V USB, [640x480 16 color VGA GPU](https://github.com/fortuna-computers/fortuna-graphics-card), SD Card storage, Wi-Fi, Audio + Speaker, USB Keyboard and Mouse, RTC (clock) and External I2C |
| **CPU and memory** | [ESP32-S3-DevKitC-1 N16R8](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html): two Xtensa cores at 240 MHz, 512 KB SRAM + 8 MB PSRAM, 16 MB flash |
| **Operating system kernel** | OS built on top of FreeRTOS, supports multiprocessing, threads, shared libraries, IPC, TCP/IP, and a standard library reminiscent of Unix |
| **Graphical applications** | [Window Manager](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/desktop.png), [Terminal](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/term.png), [Calculator](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/calc.png), [Notepad](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/notepad.png), [File Manager](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/files.png), [Music Player](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/player.png), [Synthesizer](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/synth.png) (plays MP3, MOD and WAV), [Image Viewer](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/imgview.png), [Pixel Editor](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/pixed.png), [Hex Editor](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/hexedit.png), [I2C Bus](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/i2cgui.png), among others |
| **Internet applications** | [Simple Web Browser](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/web.png), [E-mail](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/mail.png), [FTP](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/ftpwin.png), [RSS Reader](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/rss.png), [Gopher](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/gopherwin.png), [Gemini](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/gemini.png), [Wikipedia](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/wiki.png), [Weather](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/weather.png), [News](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/news.png), [Usenet](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/usenet.png) |
| **Self-hosted programming** | [git](https://git-scm.com/), [Lua](https://www.lua.org/) and [Teal](https://github.com/teal-language/tl) programming languages, and an [IDE](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/ide.png) for these programming languages |
| **Server services** (internal network only) | SSH, Telnet, HTTP (a web interface for uploading files) |
| **Emulators** | CP/M (including multiple applications), [Frotz](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/frotz.png) (text-based adventure), [CHIP-8](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/chip8.png) |
| **Games** | [Snake](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/snake.png), [Drop](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/drop.png), [Lander](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/lander.png), [Swarm](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/swarm.png), [Solitaire](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/solitaire.png) -- a [Game Library for C and Lua](https://github.com/fortuna-computers/ace-of-clubs/blob/master/doc/game/README.md) is also included |

All of this is available on the firmware. New applications can be installed on the SD card.

The following things are missing and I hope to implement them some day: proportional fonts, a self-hosted C compiler and compilation tools (make, etc), DOOM, more low-level networking tools, package management, a music tracker.

I designed the hardware, the operating system, the Window Manager, the APIs and the applications. Implementation was mostly done by Claude Code.

## Documentation

Access the full [Documentation and Tutorials](https://github.com/fortuna-computers/ace-of-clubs/tree/master/doc).

## Schematic

[![Schematic](img/schematic.png)](schematic.pdf)
