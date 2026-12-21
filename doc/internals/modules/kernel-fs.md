# fs.h

File system: mounts the root directory, the ROM disk and the SD card's FAT
partitions into ESP-IDF's VFS.

After fs_mount_root(), fs_mount_rom() and fs_mount_sd(), files are reached with the standard C functions on
Unix-style paths: fopen("/sd/games/tetris", "rb"), opendir("/sd2"). The
first FAT partition is /sd, further ones /sd2, /sd3... in partition-table
order; a card with no partition table is one volume, /sd. SD mounts are
read-write. /sys is the read-only ROM disk: flat (no directories), built
into the firmware from the programs/ folder. / is a read-only directory
listing the mount points. Names are UTF-8. See
[File systems](../filesystems.md).

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`fs_partitions`](#fs_partitions)
- [`fs_mount_root`](#fs_mount_root)
- [`fs_mount_rom`](#fs_mount_rom)
- [`fs_rom_error`](#fs_rom_error)
- [`fs_rom_image_size`](#fs_rom_image_size)
- [`fs_mount_sd`](#fs_mount_sd)
- [`fs_sd_mounted`](#fs_sd_mounted)
- [`fs_sd_open_files`](#fs_sd_open_files)
- [`fs_unmount_sd`](#fs_unmount_sd)
- [`fs_format_sd`](#fs_format_sd)
- [`fs_mounts`](#fs_mounts)
- [`fs_ram_create`](#fs_ram_create)
- [`fs_ram_delete`](#fs_ram_delete)
- [`fs_ram_size`](#fs_ram_size)
- [`fs_file_mode`](#fs_file_mode)
- [`fs_chmod`](#fs_chmod)

## Types and constants

```c fragment
#define FS_PARTITION_MAX 4                    // partitions on one card (MBR slots)
#define FS_MOUNT_MAX (FS_PARTITION_MAX + 2)   // the card's partitions, /sys and /tmp
#define FS_SLOT_NONE 0xFF                     // fs_mount_t.slot of a mount not on the card
```

```c fragment
typedef struct {
    char path[8];        // "/sys", "/sd", "/sd2"...
    uint8_t slot;        // MBR slot 1-4, 0 = card has no MBR, FS_SLOT_NONE = /sys
    const char *type;    // "FAT12", "FAT16", "FAT32", "ROM"
    uint64_t size;       // bytes
    uint64_t free;       // bytes free (0 for /sys)
    bool read_only;
} fs_mount_t;
```

One entry of the card's partition table.

```c fragment
typedef struct {
    uint8_t slot;        // MBR slot 1-4, 0 = card has no MBR (one volume)
    uint8_t type;        // partition type byte, e.g. 0C = FAT32 (0 with no MBR)
    uint32_t start;      // first sector
    uint32_t count;      // sectors
    const char *skip;    // NULL: a FAT partition fs mounts; else why it does not
                         // ("empty", "not FAT", "outside the disk")
} fs_partition_t;
```

A directory the kernel makes up, not a volume (IPC's /mq): register ops
(static, called with a NULL context) at path ("/mq"), and list it in /.
Not in fs_mounts: it holds no files. At most FS_VIRTUAL_MAX.

```c fragment
#define FS_VIRTUAL_MAX 2
esp_err_t fs_mount_virtual(const char *path, const esp_vfs_fs_ops_t *ops);
```

## fs_partitions

### Synopsis

```c fragment
esp_err_t fs_partitions(fs_partition_t out[FS_PARTITION_MAX], size_t *count);
```

### Description

Read the card's partition table into out[] and set *count: 4 entries
(slots 1-4, empty ones included) for an MBR, 1 for a card with no MBR.
Starts the card if nothing is mounted. ESP_ERR_NOT_FOUND: no card.
ESP_ERR_NOT_SUPPORTED: sector 0 is neither an MBR nor a FAT boot sector.

## fs_mount_root

### Synopsis

```c fragment
esp_err_t fs_mount_root(void);
```

### Description

Mount the root directory /: opendir("/") lists the mount points, stat("/")
is a directory, and any other path no mount claims is ENOENT (writes:
EROFS). Done once at boot; it stays mounted.
ESP_ERR_INVALID_STATE: already mounted.

## fs_mount_rom

### Synopsis

```c fragment
esp_err_t fs_mount_rom(void);
```

### Description

Mount the ROM disk at /sys. Done once at boot; it stays mounted.
ESP_ERR_INVALID_STATE: already mounted.

## fs_rom_error

### Synopsis

```c fragment
const char *fs_rom_error(void);
```

### Description

Why fs_mount_rom() refused ("ROM image refused: image built for API 2,
kernel has API 1: run make flash"); "" if it did not.

## fs_rom_image_size

### Synopsis

```c fragment
size_t fs_rom_image_size(void);
```

### Description

The length of the ROM disk's image in its flash partition (header, table
and compressed files); 0 when /sys is not mounted.

## fs_mount_sd

### Synopsis

```c fragment
esp_err_t fs_mount_sd(void);
```

### Description

Start the card, read its partition table and mount every FAT partition.
ESP_ERR_NOT_FOUND: no card in the slot. ESP_ERR_INVALID_STATE: already
mounted. ESP_ERR_NOT_SUPPORTED: the card has no FAT partition. Partitions
that fail to mount are logged and skipped; their name stays unused.

## fs_sd_mounted

### Synopsis

```c fragment
bool fs_sd_mounted(void);
```

### Description

Whether any SD partition is mounted (the card is then already started).

## fs_sd_open_files

### Synopsis

```c fragment
int fs_sd_open_files(void);
```

### Description

How many files are open on the SD partitions now, or -1 if the VFS's fd
table could not be read (logged). Open directories are not counted: the
VFS does not track them.

## fs_unmount_sd

### Synopsis

```c fragment
esp_err_t fs_unmount_sd(bool force);
```

### Description

Unmount all SD partitions, so the card can be removed. With files open
(see fs_sd_open_files) it unmounts nothing and returns
ESP_ERR_INVALID_STATE, unless force: then it closes them first, which
writes what FatFs holds but not what is still in a FILE's own buffer;
their owners' handles become invalid: files opened through the file
module (`file_vfs_detach`) answer EIO to read, write, stat and sync until
closed, and their fd numbers are freed. Nothing mounted: ESP_OK.

## fs_format_sd

### Synopsis

```c fragment
esp_err_t fs_format_sd(void);
```

### Description

Unmount the card (closing any files open on it, see fs_unmount_sd), then
erase it: a new MBR with one FAT32 partition over the whole card. Does not
mount it again. ESP_ERR_NOT_FOUND: no card.
ESP_ERR_INVALID_SIZE: the card is too small for FAT32.

## fs_mounts

### Synopsis

```c fragment
size_t fs_mounts(fs_mount_t *out, size_t max);
```

### Description

What is mounted now, /sys included (/ is not): fills out[] (up to max
entries) in path order and returns the count. The first call after
mounting a FAT volume may scan its FAT to count free space (FAT12/16, or
FAT32 with no valid FSInfo); FatFs then keeps the count.

## fs_ram_create

### Synopsis

```c fragment
#define FS_RAM_MIN   (64 * 1024)
#define FS_RAM_MAX   (4 * 1024 * 1024)
#define FS_RAM_ALIGN 4096
esp_err_t fs_ram_create(uint32_t bytes);
```

### Description

The RAM drive at /tmp: bytes of PSRAM (rounded up to FS_RAM_ALIGN) formatted
as FAT and mounted; its files are lost on delete or reset. It shows in
fs_mounts() after the card's mounts, with slot FS_SLOT_NONE.
ESP_ERR_INVALID_ARG: bytes outside FS_RAM_MIN..FS_RAM_MAX.
ESP_ERR_INVALID_STATE: already there. ESP_ERR_NO_MEM: not enough PSRAM.

## fs_ram_delete

### Synopsis

```c fragment
esp_err_t fs_ram_delete(bool force);
```

### Description

Unmount /tmp and free its memory. With files open it does nothing and
returns ESP_ERR_INVALID_STATE, unless force: then it closes them first (see
fs_unmount_sd). No RAM drive: ESP_OK.

## fs_ram_size

### Synopsis

```c fragment
size_t fs_ram_size(void);
```

### Description

The bytes of PSRAM the RAM drive holds; 0 with no RAM drive.

## fs_file_mode

### Synopsis

```c fragment
int fs_file_mode(const char *full, mode_t *mode);
```

### Description

The execute and write bits of files: on FAT the System attribute is the
execute bit and the read-only attribute clears the write bits; on /sys a
file is executable when it is an ELF file or starts with "#!". Paths are
full and resolved ("/sd/bin/x").

The permission bits of the regular file at full: 0444 or 0644, plus 0111
when it is executable. 0 with *mode set, or -errno (-ENOENT: no such file).
A folder, a volume's root, or a path outside /sys and the FAT mounts:
-ENOTSUP (the caller keeps what stat() said).

## fs_chmod

### Synopsis

```c fragment
int fs_chmod(const char *full, mode_t mode);
```

### Description

Set the executable bit (any of 0111 in mode) and the writable bit (any of
0222) of the file at full. A FAT folder: 0, nothing changes. On /sys:
-EROFS (-ENOENT if there is no such file). Outside /sys and the FAT mounts:
-ENOTSUP. FatFs errors: -ENOENT, -EROFS, -EACCES, else -EIO.
