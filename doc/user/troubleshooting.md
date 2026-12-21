# Troubleshooting

Things that go wrong, what you see, and what to do. Behavior that is merely
different from other computers is in [Oddities](oddities.md).

## Typing and the serial terminal

**Garbled characters on the serial terminal** (a typed `ls` arrives as `lq`).
The serial line is shared with the graphics card and picks up noise, mostly
while Wi-Fi is on. Type slowly, or use the keyboard plugged into the graphics
card, which is not affected. Pasting long text into the serial terminal can
lose bytes for the same reason: copy files with `httpd` or the SD card instead.

**`i2c scan` shows devices at 0x32 and 0x34 that you did not connect.** The
same noise. A real device keeps showing at the same address every time.

## The desktop

**No desktop after boot, or the windows do not react.** Rarely the window
manager misreads an answer from the card right after boot and quits; `init`
starts it again within a few seconds. If the screen stays frozen, press the
board's reset button or run `reboot` on the serial terminal.

**The screen shows a text terminal instead of the desktop.** The session is
`sh`: `config set init.session wm` and reboot. After `kshell` the card is left
in terminal mode: run `reboot`.

**A program's window is gone but the program still runs.** Open the
Processes page of [Settings](apps/gui/settings.md) and press **Kill** on it
(or use `ps` and `kill PID` in [kshell](kshell.md)).

## Programs

**A program does not stop with Ctrl-C.** A program that only computes, with no
terminal or pipe input or output, is stopped by force after up to 2 seconds.
If it is a window program, close its window, or kill it from Settings' Processes page.

**`sh: fetch: Not enough space` (any program fails to start).** Internal RAM ran
out, or is too fragmented for a task stack (up to 16 KB in one block). Run
`memwatch` (or look at Settings' Processes page): `internal largest` under 16 KB
confirms it. Reboot to get it back. To find what eats the RAM, run
`memwatch -l /sd/memwatch.csv &` for a few days and read the log
([memwatch](apps/shell/memwatch.md)). The kernel's debug console names the stack
size and the free blocks at the moment of the failure.

**`rm -r` or `du` stops on a deep folder.** A process has 32 open files and a
tree walk holds one per level, so about 29 levels is the limit.

**`Segmentation fault`.** The program crashed; only that program ended.
Exit code 139.

## Network

**`wifi` says connected, with the address 0.0.0.0, after `wifi off`.** The
status can lag behind the radio. Run `wifi on`, wait a few seconds and ask
`wifi` again.

**Wi-Fi connects but nothing is reachable.** Check the addresses `wifi` prints.
The gateway and DNS must not be 0. `ping` an address first, then a name, to
tell a routing problem from a name problem.

**`fetch`, `git` or Lua's `ssl` fail with a certificate error.** The
certificate's dates are compared with the clock (UTC). If the date is wrong, set it
with `date` or from the network (`ntp sync`); see [Wi-Fi and network](network.md). `fetch -k` skips the check
(see [fetch](apps/shell/fetch.md)).

**The time is right but in the wrong zone.** The clock holds UTC; set
`clock.utc_offset` (`config set clock.utc_offset -03:00`). After the 16.51
change, a chip set before it reads as UTC: run `ntp sync` or `date` once.

**`telnetd` or `httpd` refuse every connection.** They need `remote.password`
(`config set remote.password SECRET`) and only accept the local network unless
`remote.allow` is `any`. See [Configuration](configuration.md).

## Files and settings

**"will not last a reboot" or "No such file" when saving a setting.** There is
no SD card (or it is not mounted): settings are written to
`/sd/etc/system.conf`. Insert one and run `mount` in [kshell](kshell.md), or restart.

**A file saved with another case is "the same file".** FAT names are not case
sensitive: `A.txt` and `a.txt` are one file.

**The SD card is not seen.** Only FAT partitions on a card with an MBR
partition table are read; a GPT card shows as one unreadable slot. Reformat it
as FAT32 with an MBR table on a PC, or use kshell's `format` (it erases the
card; see [Files and volumes](volumes.md)).

## If nothing helps

Reset the board. The debug console (the board's second USB port) prints the
kernel's messages; `kshell` (see [kshell](kshell.md)) is a monitor that freezes
the computer while it runs and lets you look at processes, memory and files.
