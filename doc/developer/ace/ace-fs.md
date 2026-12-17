# ace/fs.h

Volumes and the SD card. These calls act on the whole machine: ejecting or formatting the card closes files other programs have open. Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

## Functions

- [`ace_fs_mounts`](#ace_fs_mounts)
- [`ace_fs_mount`](#ace_fs_mount)
- [`ace_fs_eject`](#ace_fs_eject)
- [`ace_fs_open_files`](#ace_fs_open_files)
- [`ace_fs_format`](#ace_fs_format)
- [`ace_fs_partitions`](#ace_fs_partitions)
- [`ace_fs_ram_create`](#ace_fs_ram_create)
- [`ace_fs_ram_delete`](#ace_fs_ram_delete)

## ace_fs_mounts

### Synopsis

```c fragment
typedef struct {
    char path[8];     // "/sys", "/sd", "/sd2"..., "/tmp"
    int slot;         // MBR slot 1-4; 0: card with no MBR; -1: not on the card (/sys, /tmp)
    char type[8];     // "FAT12", "FAT16", "FAT32", "ROM"
    uint64_t size;    // bytes
    uint64_t free;    // bytes free (0 for /sys)
    bool read_only;
} ace_mount_t;

int ace_fs_mounts(ace_mount_t *out, int max);
```

Lua: `ace.mounts()`

### Description

Fills `out` with up to `max` mounted volumes (`/sys` and the RAM drive `/tmp` included, `/` not): `/sys`, the card's volumes, then `/tmp`.

### Parameters

- `out, max`: the array and its size

### Return value

How many volumes. In Lua: a list of `{ path, slot, type, size, free, read_only }`.

## ace_fs_mount

### Synopsis

```c fragment
int ace_fs_mount(void);
```

Lua: `ace.mount()`

### Description

Starts the card and mounts every FAT partition (`/sd`, `/sd2`...).

### Return value

0, or -1 with `ENODEV` (no card), `EBUSY` (already mounted), `EINVAL` (no FAT partition) or `EIO` (card error).

## ace_fs_eject

### Synopsis

```c fragment
int ace_fs_eject(bool force);
```

Lua: `ace.eject([force])`

### Description

Unmounts the card so it can be removed.

### Parameters

- `force`: close open files first; their owners handles stop working

### Return value

0 (also when nothing is mounted), or -1 with `EBUSY` when files are open and `force` is false.

## ace_fs_open_files

### Synopsis

```c fragment
int ace_fs_open_files(void);
```

Lua: `ace.open_files()`

### Description

How many files are open on the card's volumes, by any process.

### Return value

The count.

## ace_fs_format

### Synopsis

```c fragment
int ace_fs_format(void);
```

Lua: `ace.format()`

### Description

Erases the card: unmounts it (closing open files, as a forced eject), then writes a new MBR with one FAT32 partition over the whole card. It does not mount it again.

### Return value

0, or -1 with `ENODEV`, `ENOSPC` (too small for FAT32) or `EIO`.

### Notes

Destroys everything on the card. There is no confirmation: asking is the program's job.

## ace_fs_partitions

### Synopsis

```c fragment
#define ACE_PARTITION_MAX 4
typedef struct {
    int slot;         // MBR slot 1-4; 0: card with no MBR (one volume)
    int type;         // partition type byte, e.g. 0x0C = FAT32
    uint32_t start;   // first sector
    uint32_t count;   // sectors
    char skip[24];    // "": a FAT partition that mounts; else why not
} ace_partition_t;

int ace_fs_partitions(ace_partition_t *out, int max);
```

Lua: `ace.partitions()`

### Description

Reads the card's partition table into `out`.

### Return value

How many entries: 4 for an MBR (empty slots included), 1 for a card with no MBR; or -1 with `ENODEV` or `EINVAL` (sector 0 is neither an MBR nor a FAT boot sector). In Lua: a list of `{ slot, type, start, count, skip }`, with `skip` nil for a partition that mounts.

### Notes

A card with a GPT partition table shows as one non-FAT slot.

## ace_fs_ram_create

### Synopsis

```c fragment
int ace_fs_ram_create(uint32_t bytes);
```

### Description

Creates the RAM drive: takes `bytes` of PSRAM (rounded up to 4 KB), formats it as FAT and mounts it at `/tmp`. Its files are lost when it is deleted or the computer resets. `init` creates one at boot ([`fs.tmp_size`](../../user/configuration.md#the-settings)).

### Parameters

- `bytes`: the size, from 64 KB (65536) to 4 MB (4194304)

### Return value

0, or -1 with `EEXIST` (already there), `ENOMEM` (not enough PSRAM) or `EINVAL` (size out of range).

### Notes

The whole size is reserved at once, whether files fill it or not. There is no Lua binding.

## ace_fs_ram_delete

### Synopsis

```c fragment
int ace_fs_ram_delete(bool force);
```

### Description

Unmounts `/tmp` and frees its memory; every file on it is lost.

### Parameters

- `force`: close files still open on `/tmp` first; their holders get errors from then on, as with a forced [`ace_fs_eject`](#ace_fs_eject)

### Return value

0, or -1 with `EBUSY` (files are open and `force` is false). With no RAM drive it succeeds.
