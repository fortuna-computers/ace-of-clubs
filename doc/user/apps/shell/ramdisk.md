# ramdisk

Shows, creates or deletes the RAM drive `/tmp`.

## Synopsis

```
ramdisk
ramdisk create [SIZE]
ramdisk delete [-f]
```

## Description

- `ramdisk`: prints the drive's size and free space (`/tmp: 1024 KB, 1003 KB free`), or `no RAM drive`. It exits with 0 either way.
- `ramdisk create [SIZE]`: makes the drive, formatted and mounted at `/tmp`. `SIZE` is a number with an optional `K` or `M` (`512K`, `2M`, `65536`), from 64K to 4M; the default is 1M. The size is rounded up to 4 KB and taken from memory at once.
- `ramdisk delete`: unmounts `/tmp` and frees its memory. With files open on it, it refuses; `-f` closes them first (the programs that held them get errors). With no drive it does nothing and succeeds.

`init` creates a 1 MB drive at boot (setting `fs.tmp_size`, see [Configuration](../../configuration.md)). Everything on the drive is lost when it is deleted or the computer resets. To change the size, delete and create it again, or use the RAM drive page of [Settings](../gui/settings.md#ram-drive).

## Errors

| Message | Exit | Meaning |
|---|---|---|
| `ramdisk: create: File exists` | 1 | there is a drive already |
| `ramdisk: create: Invalid argument` | 1 | the size is under 64K or over 4M |
| `ramdisk: create: Cannot allocate memory` | 1 | not enough free PSRAM |
| `ramdisk: files are open on /tmp; use -f` | 1 | `delete` with files open |
| `usage: ramdisk ...` | 2 | an unknown word, or a size that is not a number with `K` or `M` (`1G`, `1KB`, `1.5M`) |

## Examples

```sh
ramdisk
ramdisk delete
ramdisk create 2M
cp /sd/big.tar /tmp
```

See also: [Files and volumes](../../volumes.md), [ace/fs.h](../../../developer/ace/ace-fs.md).
