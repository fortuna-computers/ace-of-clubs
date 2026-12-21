# Getting started

## What you need

- The computer, with a microSD card in it (FAT32). Without a card everything
  still runs, but settings and files cannot be saved.
- Power: the ESP32 board's USB port.
- For the desktop: a monitor on the graphics card, and a USB keyboard and
  mouse plugged into the card.
- For the shell on a PC: a serial terminal program (such as `picocom` or
  `minicom`) on the board's UART port.

## First boot

When the computer starts, the kernel prints its start-up messages on the debug
console, mounts the SD card, and starts `init`, the first program. `init`
starts the shell (`sh`) on the serial terminal and, by default, the window
manager on the monitor (the setting `init.session`; see
[Configuration](configuration.md)).

If the clock chip has never been set, the computer asks for the date and then
the time (`YYYY-MM-DD`, then `HH:MM`). An empty line skips the question. You
can set the clock later with `date` or, with Wi-Fi, from the network: see
[Wi-Fi and network](network.md).

## The desktop

The monitor shows the desktop: a menu bar with the Ace of Clubs card at the
left (the Start menu) and the clock at the right. Click the card to start a
program, such as a terminal. Alt+Tab switches between windows. See
[the window manager](apps/gui/README.md).

## The shell

On the serial terminal you see the prompt of `sh`. Type a command and press
Enter. A few to try:

```sh
ls /sys
ls /sd
date
lua
```

Useful keys: Tab completes names, Up and Down browse the history, Ctrl-C stops
the running program, Ctrl-D ends input (and exits the shell: `init` starts a
new one). See [shell applications](apps/shell/README.md).

## The BOOT button

Pressing the **BOOT** button on the ESP32 board stops the whole computer and
enters [kshell](kshell.md), a small monitor for emergencies and debugging. Type
`exit` to leave it: everything goes on where it stopped.

## Where things are

| Path | What |
|---|---|
| `/sys` | the ROM disk: the system's programs, read-only |
| `/sd` | the SD card |
| `/sd/home` | your home directory (`$HOME`) |

More in [Files and volumes](volumes.md).
