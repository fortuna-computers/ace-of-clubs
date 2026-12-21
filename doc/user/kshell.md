# kshell

kshell is the **kernel shell**: a small monitor built into the kernel for
emergencies and debugging. It is not the everyday shell (that is
[`sh`](apps/shell/sh.md)). While kshell runs it **freezes the computer**: no
program gets any CPU time, so you can look at the system as it was. When you
leave it, everything goes on where it stopped.

## Entering and leaving

- Press the **BOOT** button on the ESP32 board, or
- type `kshell` in `sh`, or call `ace_kshell()` from a program.

kshell switches the graphics card to its terminal mode (so a desktop is
hidden meanwhile) and takes over the serial terminal, on its alternate screen,
showing a banner. `exit` brings everything back. If `init` cannot start, the
computer boots into kshell.

kshell talks to the terminal by itself, without the kernel's terminal layer,
so it still works when the shell has failed. It has a line editor with history
(kept between visits) and a current directory of its own. While it runs, a
program that writes to the terminal waits. Programs are not started from
kshell.

With Wi-Fi on, bytes typed on the serial terminal can arrive garbled (see
[Oddities](oddities.md)); kshell over the UART is best used with Wi-Fi off.

## Commands

Type `help` for the list, `help SECTION` or `help COMMAND` for details.
Numbers in memory and disk commands are hexadecimal (`0x` optional).

**Files**

| Command | What it does |
|---|---|
| `ls [PATH]` | list a directory (`ls /` lists the volumes) |
| `cat FILE` | print a file |
| `catb FILE` | show a file as hex and text |
| `cd [DIR]`, `pwd` | change and show kshell's directory |
| `mkdir DIR`, `rmdir DIR` | make and remove a directory |
| `rm FILE` | delete a file |
| `cp FILE NEW`, `mv PATH NEW` | copy, move or rename (asks before replacing) |
| `write FILE` | type lines into a file; an empty line ends |
| `edit FILE` | a full-screen editor (Ctrl-S saves, Ctrl-Q quits) |

**SD card**

| Command | What it does |
|---|---|
| `mount` | mount the card if needed, list the volumes |
| `eject [-f]` | unmount the card so it can be removed (`-f`: close open files) |
| `part` | the card's partition table |
| `format` | erase the card and make one FAT32 partition (asks first) |
| `sd` | the card's type, size and name |
| `sdr SECTOR` | one 512-byte sector, as a hex dump |

**Memory**

| Command | What it does |
|---|---|
| `ram ADDR` | 256 bytes of memory from ADDR (`ram START..END` for a range) |
| `wram ADDR BYTE...` | write bytes to memory |
| `mmap` | the memory map: what `ram` can reach |
| `heap` | the heaps: total, free, largest block, lowest free |

**Processes**

| Command | What it does |
|---|---|
| `ps` | the processes, and how many of the system's 40 file descriptors are open (`descriptors: 3 files open of 40`; the other 24 of ESP-IDF's 64 are kept for sockets) |
| `kill PID` | stop a process when kshell exits |
| `tasks` | the FreeRTOS tasks: state, priority, core, stack, CPU use |

**Graphics card and system**

| Command | What it does |
|---|---|
| `gpu` | the link to the graphics card; `gpu send`, `demo`, `resync`, `clock` |
| `audio` | the audio output: status; `audio tone HZ MS` plays a square wave; `audio sweep SLOT DATA FMT [left\|right\|both]` is a diagnostic: a 1 kHz sine at -48, -42, ... 0 dBFS (1 s each) straight to the I2S output, bypassing the mixer and the volume, in the given frame format (SLOT 16, 24 or 32 bits wide, DATA 16, 24 or 32 with DATA <= SLOT, FMT `philips`, `msb` or `pcm`; `left`/`right` silence the other slot; the default format, 24 16 philips, is restored at the end); `audio speaker on\|off` switches the speaker (saved in `/sd/var/speaker` like the volume); `audio mixtest` queues a 1 s tone in the mixer (it plays after kshell exits); `audio synthtest` queues a C major scale on the synthesizer the same way (8 square notes, 250 ms apart; `audio` also shows how many of the 16 synth channels are busy); `audio pcmtest` queues about 186 ms of a 440 Hz square wave on a PCM stream the same way (`audio` also shows `pcm N/2, underruns N`); `audio beep` queues the system beep the same way; `audio volume [N]` shows or sets the master volume (0..100, saved in `/sd/var/volume` about 1 s later; kshell freezes the saving task, so a change made in kshell is written after you leave; `audio` shows `saves N, save failures N`) |
| `testmode [on\|off]` | show or set test mode for the board test battery (settings kept in RAM, `/sd/etc/system.conf` ignored); applies after the next reset; while it is on, the boot prints `Test mode is on: ...` before init starts |
| `date` | show the date and time; `date YYYY-MM-DD HH:MM[:SS]` sets them |
| `help [NAME]` | help |
| `exit` | leave kshell |

Ctrl-C stops a long `ls`, `cat` or `catb`. `ram` and `wram` check every
address first, so a wrong one gives an error instead of crashing the computer.
