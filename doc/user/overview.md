# Overview

Ace of Clubs is a homebrew computer, the first of a series named after playing
cards. It is a small, complete system: its own operating system, its own
graphics card, a shell, a window manager and a set of programs. It does not run
Linux: the system is written from scratch and runs on
[FreeRTOS](https://www.freertos.org/).

## The hardware in a few lines

- The computer is an **ESP32-S3** (N16R8: 16 MB of flash, 8 MB of PSRAM) running
  at 240 MHz.
- A separate **graphics card**, built on a Raspberry Pi Pico 2, produces the
  VGA picture and reads the USB keyboard and mouse. It talks to the computer
  over SPI.
- A **microSD card** holds your files. A battery-backed **clock chip** (DS1307)
  keeps the time.
- Two USB ports of the ESP32 board: one is a serial terminal (UART), the
  other the debug console.

The details are in [Internals](../internals/README.md).

```
  keyboard, mouse        monitor
         |                  ^
         v                  |
   +--------------------------+  SPI   +---------------------+
   |  graphics card (Pico 2)  |<------>|  ESP32-S3 computer  |
   +--------------------------+        |  kernel + programs  |
                                       +----------+----------+
                                         microSD, clock, UART
```

## Two ways to use it

**The window manager.** By default the computer boots into a desktop: a menu
bar at the top, a Start menu, and windows you move, resize, minimize and
maximize. See [the window manager](apps/gui/README.md).

**The shell.** `sh` is always running on the serial terminal (UART). It is a
small Unix-style shell with pipes, redirection, variables, aliases and
a line editor, and it runs about forty standard tools (`ls`, `grep`, `sed`,
...), the `vi` editor and Lua. See [shell applications](apps/shell/README.md)
and [POSIX applications](apps/posix/README.md).

Both run at the same time: the desktop on the monitor, and the shell on the
serial terminal. The `term` program gives you a shell inside a window.

## Programs

Programs are ordinary C programs, compiled to ELF files. They live on the
built-in **ROM disk** (`/sys`, part of the firmware) or on the **SD card**
(`/sd`). Each runs as its own process, with its own memory, open files,
environment and current directory. You can write your own: see the
[developer documentation](../developer/README.md).

## What is different

Ace of Clubs is Unix-like but small, and some things are different on purpose:
there are no users or permissions, and the file system is FAT. They are
collected in [Oddities](oddities.md).
