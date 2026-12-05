# kshell

kshell is the computer's built-in monitor. It's what you get when the
computer starts. It shows the Ace of Clubs card with the system's
details beside it, then the prompt:

     .------------------------.
     | A                      |
     |         .d88b.         |   Ace of Clubs 0.1
     |        d888888b        |   ----------------
     |        Y888888P        |   Chip    ESP32-S3 rev 0.2, 2 cores @ 240 MHz
     |   .d88b. Y88P .d88b.   |   Flash   16M
     |  d8888888b88d8888888b  |   RAM     347K free of 406K
     |  Y8888888P88Y8888888P  |   PSRAM   8185K free of 8192K
     |   "Y88P"  88  "Y88P"   |   Built   2026-12-04 08:58, ESP-IDF v6.1.1
     |          d88b          |
     |        d888888b        |   Type help for the commands.
     |                      A |
     '------------------------'

    />

RAM is the chip's internal memory; PSRAM is the 8 MB external memory
chip. "Free" is what is left after the system started.

The prompt shows the current directory (`/` at start, `/sd` after
`cd /sd`). Type a command and press Enter. `help` lists the commands by section
(files, disk, memory, process, graphics, system); `help SECTION`
explains the commands of one section, e.g. `help files`, and
`help COMMAND` explains one command, e.g. `help cp`.

Editing works as described in [the terminal](terminal.md) (Backspace,
Ctrl-U, accented letters), plus a command history:

| Key | What it does |
| --- | --- |
| Up | Shows the previous command; press again to go further back. |
| Down | Goes forward again, back to the line you were typing. |

kshell remembers the last 16 commands (an empty line or the same command
twice in a row is remembered once). Press Enter to run the command shown,
or edit it first: the edited line runs as a new command and the old one
stays in the history as it was.

All numbers are **hexadecimal**; the `0x` prefix is optional, so `42` and
`0x42` are the same.

## Programs and processes

Besides its own commands, kshell runs **programs**: files holding
compiled C code. The ones that come with the computer are on the ROM
disk, `/rom`:

| Program | What it does |
| --- | --- |
| `hello [ARG...]` | Says hello and shows the words it was given. |
| `count N` | Counts from 1 to N, one number a second. |
| `upper` | Type lines and see them in capitals; an empty line ends it. |
| `lua` | The Lua language (see [Lua](lua.md)). |
| `sh` | The shell: pipes, redirections, variables (see [The shell](shell.md)). |
| `leak` | A test: leaves memory and files behind for the system to take back. |
| `fdtest` | A test: checks files and the current directory; run it from `/sd`. |

kshell looks for a program **in the current directory**, so go there
first, then type the program's name and its words, and press Enter:

    /> cd /rom
    /rom> hello a b

A name with a `/` in it is a path, so `/rom/hello` works from anywhere
(and `rom/hello` from `/`). kshell waits until the program ends, then
shows the prompt again. The program starts in kshell's current
directory, so it can open files there by name (`lua game.lua` in `/sd`). If the program ended with an error, kshell says
so (`count: exit 1`). A file that is not a program gives `not a program`.

While a program runs, the terminal is the program's: typed lines are
edited as in [the terminal](terminal.md) (Backspace, Ctrl-U, no history)
and go to the program when you press Enter.

End the line with ` &` to run a program **in the background**: kshell
shows its process number and gives the prompt back at once. When it
ends, kshell says so before the next prompt:

    /rom> count 30 &
    [4]
    /rom> ps
      PID  PARENT  STATE        PSRAM     RAM  NAME
        1       0  running          0       0  kshell
        4       1  running        964       0  count
    /rom> kill 4
    [4] count killed

Each running program is a **process** with a number (PID). `ps` lists
them; kshell itself is process 1. `kill PID` stops one. The PID is
written in **decimal**, as `ps` shows it, unlike kshell's other numbers.
`PSRAM` and `RAM` are the bytes a program holds, in decimal: its code and
`malloc` memory in PSRAM, and its fast memory in the chip's internal RAM.
When a program ends, however it ends, the system frees all its memory
and closes the files it left open.
At most 16 processes exist at once; one more gives
`could not start: No more processes`.

A background program still writes to the terminal, so its output can
land in the middle of the line you are typing. One that reads the
terminal (like `upper &`) competes with kshell for what you type, so run
those in the foreground.

**Ctrl-C** stops the program running in the foreground: the terminal shows
`^C` and kshell's prompt comes back. It works even on a program that is
busy computing (after up to 2 seconds). Background programs are not
affected; use `kill`. At kshell's prompt, Ctrl-C drops the line you were
typing. Ctrl-C also stops kshell's own long output: `ram`, `cat`, `catb`
and `ls` show `^C` and stop. Other keys pressed while they print are
thrown away.

`tasks` lists what the processor is running underneath: every FreeRTOS
task, kshell's own and the system's as well as one per program.

    /rom> tasks
    NAME              STATE  PRIO  CORE  STACK FREE    CPU
    IDLE0             ready     0     0         780   98.0%
    IDLE1             ready     0     1         796   99.8%
    count             block     1   any        4364    0.0%
    kshell            run       1   any        3904    1.7%
    ...

`STATE` is `run` (on a core now), `ready` (waiting for a core), `block`
(waiting for something, like a key or a timer), `susp` (stopped). `PRIO`
is the priority: a higher one runs first. `CORE` is the core the task is
tied to, or `any`. `STACK FREE` is the least stack space, in bytes, the
task has had free since it started; near 0 means it almost overflowed.
`CPU` is the share of one core's time the task has used since the
computer started; the `IDLE` tasks get what nobody else wants.

## The clock: `date`

The computer keeps the date and time on a clock chip with its own coin
cell, so it runs while the computer is off. Files you write get their
date from it.

When the clock was never set (a new chip, or the coin cell ran out), the
computer asks for the date and time while it starts, before kshell:

    The clock is not set.
    Type the date and time, or an empty line to leave the clock as it is.
    Date (YYYY-MM-DD): 2026-12-04
    Time (HH:MM[:SS]): 14:30
    Clock set to 2026-12-04 14:30:00.

The time is 24-hour; seconds can be left out (they are then 0). A wrong
date or time is explained and asked again. An empty line skips: the clock
stays unset, and files get no date until you set it.

`date` shows the date and time, then asks for new ones the same way.
Press Enter on an empty line to leave the clock as it is:

    /> date
    Now: 2026-12-04 14:31:07 (Fri)
    Type the date and time, or an empty line to leave the clock as it is.
    Date (YYYY-MM-DD):
    Clock not changed.

The clock holds local time; there are no time zones. Years 2000 to 2099.

## Looking at memory: `ram`

    ram ADDR          shows 256 bytes (16 lines) starting at ADDR
    ram START..END    shows memory from START to END, END included

Each line shows the address, 16 bytes in hex, and the same bytes as text
(`.` for bytes that aren't printable):

    /> ram 3FC88000..3FC8801F
    3FC88000  04 06 03 00 0C 08 7C FB  00 08 40 B0 B0 91 46 00  |......|...@...F.|
    3FC88010  00 0C 0B 82 C8 E0 80 80  60 00 18 40 00 99 A1 B0  |........`..@....|

Addresses are the processor's real addresses. Internal RAM starts at
`3FC88000`; `mmap` (below) shows everything you can read. Addresses that
aren't memory, such as `0`, are refused:

    /> ram 0
    ram: 00000000 is not readable memory (see mmap)

Ctrl-C stops a long dump.

## The memory map: `mmap`

`mmap` lists the chip's memory regions and what you can do with each
(`r` read, `rw` read and write, `-` nothing):

    /> mmap
    Region      Start     End       Size  Access
    Ext. data   3C000000  3DFFFFFF  32M   mapped (below)
    DRAM        3FC88000  3FCF7FFF  448K  rw
    D-cache     3FCF8000  3FCFFFFF  32K   -
    ROM         40000000  4005FFFF  384K  r
    ...
    Mapped now:
                3C000000  3C01FFFF  128K  r  flash at 00020000
                3C030000  3C82FFFF  8M    rw PSRAM at 00000000
    ...

The two "Ext." windows show flash and PSRAM, but only the parts listed
under "Mapped now". Each line there says where the block comes from: an
offset in the flash chip, or in PSRAM. Both windows share one map, so the
same offset in `3C…` and in `42…` shows the same memory.

## Free memory: `heap`

`heap` shows how much of each kind of memory is free, in KB:

    /> heap
    Heap (KB)     total     free  largest  min free
    internal        398      328      244       292
    PSRAM          8192     8184     8064      8184
    DMA             390      320      244       285
    Programs hold 0 bytes of PSRAM and 0 of internal RAM (0 processes).

`internal` is the chip's own fast RAM, `PSRAM` the 8 MB memory chip, and
`DMA` the part of internal RAM that devices can reach directly. `largest`
is the biggest single block free: much less than `free` means the memory
is in many small pieces. `min free` is the least that was ever free since
the computer started. The last line adds up what programs hold (`ps` shows
it per program).

## Changing memory: `wram`

    wram ADDR BYTE...  writes the bytes to memory, starting at ADDR

    /> wram 3FCF0000 48 69 21 00
    /> ram 3FCF0000..3FCF0003
    3FCF0000  48 69 21 00                                       |Hi!.|

`wram` writes to RAM only: internal RAM, RTC RAM and mapped PSRAM (see
`mmap`). Flash and ROM are refused. `wram` prints nothing when it works. If any byte is wrong (not hex, or more
than `FF`), nothing is written. Be careful: writing over memory the kernel
is using can crash the computer.

## The SD card: `sd` and `sdr`

    sd             starts the SD card and shows what it is
    sdr SECTOR     shows one 512-byte sector of the card

Run `sd` first, and again after swapping the card:

    /> sd
    Type:          SDHC/SDXC
    Capacity:      30720000 sectors (15000 MiB)
    Name:          SD
    Manufacturer:  FE, OEM 42
    Revision:      2.0
    Serial:        00000A03
    Made:          2025-02
    Bus clock:     20000 kHz

With no card in the slot it says `sd: no card in the slot`.

`sdr` reads one sector (sectors are numbered from 0, in hex like every
number) and shows it the same way `ram` shows memory, with the offset
inside the sector in the address column. Sector 0 holds the card's
partition table; it ends with the bytes `55 AA`:

    /> sdr 0
    ...
    000001B0  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 82  |................|
    000001C0  03 00 0C FE FF FF 00 20  00 00 00 A0 D4 01 00 00  |....... ........|
    ...
    000001F0  00 00 00 00 00 00 00 00  00 00 00 00 00 00 55 AA  |..............U.|

A sector is 32 lines, more than a 24-line screen: the top scrolls away.

If the card is mounted (see below), `sd` shows its info without restarting
it.

## The graphics card link: `gpu`

    gpu                show the link: clock, IRQ and BUSY pins
    gpu send BYTE...   send bytes, show the bytes the card sent back
    gpu demo           draw a test picture for 5 s, then back to text
    gpu resync         pulse RESYNC: the card drops unrun bytes
    gpu clock KHZ      set the SPI clock (decimal kHz, e.g. 1200)

These talk to the Fortuna Graphics Card byte by byte, for testing. The
bytes are the card's commands (see its protocol in the
fortuna-graphics-card project), in hex. SPI sends and receives at the
same time, so `gpu send` shows one byte back for every byte sent: the
card's events, or `FF` when it has nothing to say.

    /> gpu
    Link:   SPI2, mode 3, 1200 kHz
    IRQ:    high (no events)
    BUSY:   low (ready)

The card's echo command `F3 2A` answers `2A`; send two `FF` (no-op)
bytes after it to read the answer back:

    /> gpu send f3 2a ff ff

`gpu demo` switches the card to graphics mode (320x240), draws a white
frame, a red ball, a yellow line and "Ace of Clubs" on blue, keeps it on
screen for 5 seconds, then switches back to terminal mode. Switching
modes clears the screen, so the terminal comes back empty.

With no card connected, BUSY reads high and `gpu send` says
`gpu: card stayed busy (is it connected?)` after 2 seconds.

## Files

The SD card is mounted when the computer starts, if a card is in. Paths
are Unix-style, with `/` between names. The card's first FAT partition is
`/sd`; a card with more FAT partitions also has `/sd2`, `/sd3`... Files
can be read and written.

`/rom` is the ROM disk: files built into the firmware, always there, even
with no card. It is read-only and flat (no directories); its size is the
sum of its files. Changing it means building and flashing new firmware.

`/` itself is a read-only directory that holds the mounted volumes.
File names can use any letters (they are UTF-8, as on a PC).

    ls [PATH]      lists a directory (no PATH: the current one)
    cat FILE       prints a file
    catb FILE      shows a file in hex, like ram
    cd [DIR]       changes the current directory (no DIR: back to /)
    pwd            shows the current directory
    mkdir DIR      makes a directory
    rm FILE        deletes a file
    rmdir DIR      deletes an empty directory
    cp FILE NEWFILE  copies a file
    mv PATH NEWPATH  renames or moves a file or directory
    write FILE     type lines into a file (replaces it)
    mount          mounts the card if needed and lists what is mounted
    eject [-f]     unmounts the card so you can take it out
    part           shows the card's partition table
    format         erases the card (asks first)

Paths can be absolute (`/sd/docs/a.txt`) or relative to the current
directory (`docs/a.txt`, `../games`). `ls /` lists the mounted volumes:

    /> mount
    Path  Slot  Type        Size        Free  Mode
    /rom  -     ROM        1 KiB      0 KiB  read-only
    /sd   1     FAT32  14996 MiB  14991 MiB  read-write
    /> cd /sd
    /sd> ls
                              28  filename.txt
    /sd> cat filename.txt
    Hello, world!
    /sd> catb filename.txt
    00000000  48 65 6C 6C 6F 2C 20 77  6F 72 6C 64 21 0A        |Hello, world!.|

`ls` shows the date, the size in bytes (or `<DIR>` for a directory) and
the name. Files written without a clock have no date.

`write` is a quick way to put text in a file. It replaces the file if
it exists, then takes the lines you type (Backspace works) until you
enter an empty line:

    /sd> mkdir notes
    /sd> write notes/a.txt
    Type the lines of /sd/notes/a.txt; an empty line ends.
    hello world
    second line

    /sd> cat notes/a.txt
    hello world
    second line

`rm` deletes files only; a directory needs `rmdir`, and must be empty
first. There is no undo.

`cp` copies one file, to any volume (`cp /rom/README /sd/readme.txt`).
NEWFILE is the full new name, not a directory to copy into. If NEWFILE
exists, `cp` asks `Replace ...? (y/N)` first. If the copy fails (a full
card, say), the partial copy is removed.

`mv` renames a file or directory, or moves it elsewhere on the same volume
(`mv notes/a.txt old/a.txt`). It also asks before replacing a file. It
can't move between volumes: use `cp`, then `rm`.

New files get the date and time from the clock (see `date`).

`part` shows the card's partition table (the MBR's four slots): the
partition type byte (`0C` is FAT32), the first sector, the size in
sectors and MiB, and where it is mounted, or why it is not:

    /> part
    Slot  Type       Start    Sectors       Size  Status
    1     0C          8192   30711808  14996 MiB  /sd
    2     00             0          0      0 MiB  empty
    3     00             0          0      0 MiB  empty
    4     00             0          0      0 MiB  empty

A card with no partition table (one FAT volume over the whole card) shows
a single line with slot `-`.

To swap the card: `eject`, take it out, put the new one in, then `mount`.
Taking the card out without `eject` leaves the old card mounted, and what
programs were still writing may never reach it.

If a program still has files open on the card, `eject` refuses and says
how many. `eject -f` closes them and ejects anyway; the program loses
whatever it had not yet handed to the file system.

`format` erases the whole card and makes one FAT32 partition, the layout
computers and cameras use. It shows the card and asks first; only `y` or
`yes` goes ahead:

    /> format
    Card SD, 15000 MiB. Everything on it will be lost.
    Erase card? (y/N) y
    Formatting...
    Path  Slot  Type        Size        Free  Mode
    /rom  -     ROM        1 KiB      0 KiB  read-only
    /sd   1     FAT32  14996 MiB  14996 MiB  read-write
