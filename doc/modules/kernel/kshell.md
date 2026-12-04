# kshell (kernel shell)

Part of the kernel. See [design.md](../../design.md) for the overview.

- kshell is built into the kernel and is the first thing built.
- It starts as a simple monitor (e.g. showing memory) and grows into a tool for inspecting the kernel (e.g. listing processes).
- It works from any [terminal](terminal.md) and keeps working if the shell or GUI crash.
- During early development the computer boots to kshell on the serial terminal (UART).

Related: [shell](../apps/shell.md) (the full shell that follows kshell).

## Implementation (`src/kernel/kshell/`)

- Interface: `void kshell_run(tty_t *tty)` prints "Welcome to kshell!" and reads and runs commands from that TTY forever. `main.c` calls it on the UART TTY after clearing the screen.
- Commands live in a table (name, handler, help text) in `kshell.c`; `help` is generated from it. Adding a command = one handler + one table row.
- `kshell_mem.c` is kshell's view of the address space: a table of the chip's regions (name, range, access) plus the live MMU mappings. Commands ask it before touching memory.
- `kshell_line.c` is kshell's line editor (pure C, host-tested). kshell puts its TTY in raw mode (`tty_set_mode(tty, 0)`) and feeds every byte to `kshell_line_input()`, which echoes and returns the finished line on Enter. Keys: Backspace/DEL, Ctrl-U, Up/Down for the history (16 lines; blank lines and a repeat of the newest are skipped). Other escape sequences are dropped. Editing a recalled line makes it a new line; history entries never change. It moves out into a readline-style library when the shell needs it (DECISIONS.md, TTY structure).
- `kshell_parse.c` (word splitting, hex numbers, ranges) and `kshell_format.c` (dump lines, sizes) are plain C, host-tested in `test/`.

### Commands

| Command | What it does |
| --- | --- |
| `ram ADDR` | hex dump of 256 bytes (16 lines of 16) from ADDR |
| `ram START..END` | hex dump from START to END, both included |
| `wram ADDR BYTE...` | write the bytes from ADDR on; silent on success |
| `mmap` | memory map: the chip's regions and what the MMU maps now |
| `sd` | start the SD card and show its info (type, size, name, serial, date, bus clock) |
| `sdr SECTOR` | hex dump of one 512-byte SD card sector; the address column is the offset in the sector |
| `help` | list the commands |

- Addresses are raw CPU addresses. Numbers are always hex; `0x` is optional.
- Every address is checked against the region table before it is touched: reading an unmapped address would panic the CPU. A bad address gives `ram: 00000000 is not readable memory (see mmap)` instead. Checks run once per 4 KiB block (regions and MMU pages are 4 KiB aligned).
- Readable: DRAM, IRAM, ROM, RTC RAM, and pages the MMU maps into the external windows (`3C000000`, `42000000`): flash or PSRAM. Writable: DRAM, RTC RAM, mapped PSRAM. The cache memory (I-cache at the bottom of IRAM, D-cache at the top of DRAM) is refused: reads give zeros, and writes would corrupt the cache.
- Reads always load the aligned 32-bit word and pick the byte, because the instruction buses (ROM, IRAM, flash code) fault on byte loads.
- The MMU lookup uses `mmu_hal_vaddr_to_paddr()` directly: `esp_mmu_vaddr_to_paddr()` logs an error for every unmapped page. The S3 has one MMU table for both windows, so the same offset in `3C…` and `42…` shows the same memory.
- `wram` parses all bytes before writing any, so a typo writes nothing.
- Dump line: `3FC88000  48 65 6C 6C 6F 00 ...  |Hello...|` (address, 16 bytes in two groups of 8, text with `.` for non-printable). An unaligned start begins exactly at that address.
