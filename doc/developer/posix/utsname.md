# sys/utsname.h

The name and version of the system.

## Functions

**Supported:** `uname`

## Different from POSIX

`int uname(struct utsname *name)` fills the five fields (each up to 64 characters) and returns 0.
A `NULL` argument fails with `EFAULT`.

| Field | Value |
|---|---|
| `sysname` | `Ace of Clubs` |
| `nodename` | the host name: the `wifi.hostname` setting, or the default when it is unset |
| `release` | the firmware version, `PROJECT_VER` in `kernel/CMakeLists.txt` (`0.1`) |
| `version` | the build's git short hash and date, `a1b2c3d 2026-12-20`; the hash ends in `-dirty` when the tree had uncommitted changes, and is `unknown` outside a git tree |
| `machine` | `esp32s3` |

The hash and date are stamped when a kernel source changes, so a commit that touches only
programs keeps the old hash until the next kernel rebuild. The `uname` tool prints the fields
(`uname -a`).
