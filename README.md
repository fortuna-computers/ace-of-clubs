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
| **Graphical applications** | [Window Manager](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/desktop.png), [Terminal](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/term.png), [Calculator](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/calc.png), [Notepad](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/notepad.png), [File Manager](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/files.png), [Music Player](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/player.png), [Synthesizer](https://raw.githubusercontent.com/fortuna-computers/ace-of-clubs/refs/heads/master/img/synth.png), Image Viewer, Pixel Editor, Hex Editor, I2C Bus, among others |
| **Internet applications** | Simple Web Browser, E-mail, FTP, RSS Reader, Gopher, Gemini, Wikipedia, Weather, News, Usenet |
| **Self-hosted programming** | Runs programs in Lua and Teal, a IDE for these programming languages is included |
| **Emulators** | CP/M (including multiple applications), Frotz (text-based adventure), CHIP-8 |

All of this is available on the firmware. New applications can be installed on the SD card.

The following things are missing and I hope to implement them some day: proportional fonts, a self-hosted C compiler and compilation tools (make, etc), DOOM, more low-level networking tools, package management, a music tracker.

## Documentation

[Documentation](https://github.com/fortuna-computers/ace-of-clubs/tree/master/doc)
