# Kernel overview

The kernel is an ESP-IDF project (ESP-IDF v6.1.1, a single component) that runs on
FreeRTOS. It adds what FreeRTOS lacks to make a Unix-like system: processes,
per-process memory and files, a file system tree, terminals, networking, and a
loader for programs compiled to ELF files.

```
  programs (ELF files in /sys or /sd)       sh, wm, lua, vi, your own
  -----------------------------------------------------------------
  the system call table (sdk/symbols.txt)   the ABI: newlib names + ace_*
  -----------------------------------------------------------------
  kernel modules
     proc   loader   mem   file   fs   ipc   tty/terminal
     net    clock    config  gfx   kshell   lib   audio
  -----------------------------------------------------------------
  drivers   tty (UART0)  pty  sd (SPI3)  gpu (SPI2)  ds1307  i2c
            temp  i2s_out
  -----------------------------------------------------------------
  ESP-IDF (FreeRTOS, lwIP, mbedTLS, FatFs, VFS)      the chip
```

There is **no memory protection** (the ESP32-S3 has no MMU for this): programs are
trusted. What the kernel does catch is a CPU fault inside a program, which ends
only that process.

## Modules

| Module | What it does | Page |
|---|---|---|
| `proc` | the process table on top of FreeRTOS tasks; spawn, wait, kill, threads, the program-facing C library | [Processes](processes.md), [kernel-proc](modules/kernel-proc.md) |
| `loader` | loads program ELF files into PSRAM and links them to the system call table | [Processes](processes.md), [kernel-loader](modules/kernel-loader.md) |
| `mem` | tracked allocation: every block belongs to a process | [Memory](memory.md), [kernel-mem](modules/kernel-mem.md) |
| `file` | open files and descriptors: terminals, files, pipes, directories, sockets, queues | [File systems](filesystems.md), [kernel-file](modules/kernel-file.md) |
| `fs` | volumes: the root, the ROM disk, FAT partitions on the SD card | [File systems](filesystems.md), [kernel-fs](modules/kernel-fs.md) |
| `ipc` | POSIX message queues | [IPC](ipc.md), [kernel-ipc](modules/kernel-ipc.md) |
| `net` | Wi-Fi, lwIP sockets, TLS, NTP | [Networking](networking.md), [kernel-net](modules/kernel-net.md) |
| `audio` | the mixer task: sums the sound sources, master volume, limiter, writes the I2S output | [kernel-audio](modules/kernel-audio.md) |
| `clock` | the system clock from the DS1307 | [kernel-clock](modules/kernel-clock.md) |
| `config` | the `system.conf` settings | [kernel-config](modules/kernel-config.md) |
| `gfx` | the graphics card's byte stream for programs | [kernel-gfx](modules/kernel-gfx.md) |
| `kshell` | the stop-the-world monitor | [kshell](../user/kshell.md), [kernel-kshell](modules/kernel-kshell.md) |
| `lib` | UTF-8 and path helpers | [kernel-lib](modules/kernel-lib.md) |

The drivers have a page each: [Kernel drivers](drivers/README.md).

The source layout is in [Build system](build.md): public module interfaces are
headers in `kernel/` and `kernel/drivers/`; each module's sources are in
`kernel/<module>/`.

## Ideas that run through it

- **Everything a process owns is tracked** (memory, descriptors, threads, queues,
  sockets, TLS sessions) and freed when it ends, however it ends.
- **Descriptors, not special cases.** A terminal, a file, a pipe, a pseudo-terminal,
  a socket and a message queue are all file descriptors; `read`, `write`, `close`
  and `poll` work on all.
- **The ABI is a list of names.** A program is linked at load time against
  `sdk/symbols.txt`; the same file makes the program build fail early.
- **Kernel calls fail with `-errno`;** the program-facing wrappers turn them into
  `-1` and `errno`.
- **Waiting is killable.** Blocking calls wait in 100 ms steps and ask whether the
  process was told to stop, which is how Ctrl-C and `kill` reach a sleeping program.
- **Pure logic is separate from ESP-IDF** and tested on the PC (`make test`).
