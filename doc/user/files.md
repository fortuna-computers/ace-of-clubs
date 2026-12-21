# Files and volumes

All files are in one tree, as on Unix. Paths use `/`. The root, `/`, is
virtual: it only lists the volumes mounted below it.

## Volumes

| Mount point | What it is |
|---|---|
| `/sys` | the **ROM disk**: the programs and files built into the firmware, including the documentation in `/sys/doc` and CP/M's drives A: to D: in `/sys/cpm`. Read-only: the only way to change it is to rebuild and flash the firmware |
| `/sd` | the first FAT partition of the SD card |
| `/sd2`, `/sd3`... | further FAT partitions of the same card |
| `/tmp` | the **RAM drive**: a FAT disk in memory, 1 MB by default. Fast, and empty after every reset |

The SD card is mounted at boot if one is inserted. Only FAT partitions with a
classic (MBR) partition table are read; a card with a GPT table shows as one
unreadable slot.

## The RAM drive

`/tmp` is for temporary files: build output, downloads you will unpack, anything
you can lose. It behaves like the SD card (folders, `chmod +x`, `df`), but it
lives in the computer's memory, so nothing on it survives a reset or power off.
`init` creates it at boot with the size in `fs.tmp_size` (1M by default; empty
or `0` for none), and [`ramdisk`](apps/shell/ramdisk.md) creates it again with
another size, or deletes it.

## The SD card

- **Names.** FAT file names are not case sensitive (`A.txt` and `a.txt` are
  the same file) but keep the case you gave them. UTF-8 names work.
- **Dates.** Files get the real date, from the clock. If the clock was never
  set, dates count from 1980-01-01 from boot.
- **Home.** `/sd/home` is `$HOME`. The shell runs `/sd/home/.shrc` when it
  starts (see [Configuration](configuration.md)).
- **Speaker.** `/sd/var/speaker` holds `on` or `off`, the speaker switch (the headphones play only with the speaker off), written about a second after each change.
- **Volume.** `/sd/var/volume` holds the saved master volume, one number from 0 to 100, written about a second after each change.
- **Settings.** `/sd/etc/` holds your settings and menu entries.
- **Programs.** A program you build is copied to the card and run by path
  (`/sd/hello`). Lua modules go in `/sd/lib/lua/`.

## Removing the card

Eject the card before pulling it out, so nothing is half written. From the
shell use the `eject` command of [kshell](kshell.md) (press BOOT, type
`eject`, then `exit`); it refuses while files are open on the card, and
`eject -f` closes them first. Programs can do the same with `ace_fs_eject()`
([developer documentation](../developer/README.md)).

A new or empty card can be formatted from kshell with `format`: it erases the
card and makes one FAT32 partition. It asks first.

## Limits

- A file can have one writer and any number of readers at once.
- At most 32 files are open per process (see [Oddities](oddities.md)).
- There are no owners or links; a file only has an execute and a write bit (see [Oddities](oddities.md)).
