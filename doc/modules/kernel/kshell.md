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
- `kshell_parse.c` (word splitting, hex numbers, ranges) and `kshell_hexdump.c` (dump line format) are plain C, host-tested in `test/`.

### Commands

| Command | What it does |
| --- | --- |
| `ram ADDR` | hex dump of 640 bytes (40 lines of 16) from ADDR |
| `ram START..END` | hex dump from START to END, both included |
| `wram ADDR BYTE...` | write the bytes from ADDR on; silent on success |
| `help` | list the commands |

- Addresses are raw CPU addresses. Numbers are always hex; `0x` is optional.
- Every address is checked with `esp_ptr_byte_accessible()` before it is touched: reading an unmapped address would panic the CPU. A bad address gives `ram: 00000000 is not readable memory` instead.
- `wram` parses all bytes before writing any, so a typo writes nothing.
- Dump line: `3FC88000  48 65 6C 6C 6F 00 ...  |Hello...|` (address, 16 bytes in two groups of 8, text with `.` for non-printable). An unaligned start begins exactly at that address.
