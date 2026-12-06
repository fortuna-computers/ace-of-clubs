# C compiler

Built-in application. See [design.md](../../design.md) for the overview.

Runs on the ESP32 and produces ELF files for elf\_loader. Current plan (not final):

1. An Xtensa assembler, possibly inside TinyCC (xtensa-asm.c).
2. TinyCC as the C front end.
3. An Xtensa back end for TinyCC.

TinyCC's built-in linker plus elf\_loader's load-time linking should make a separate linker unnecessary. A simplified language of its own remains an alternative.

## Compiler research

No ready-made compiler combines static typing, native code and running on the ESP32. The relevant candidates:

| Option | Runs on the ESP32? | Notes |
| --- | --- | --- |
| [xcc700](https://github.com/valdanylchuk/xcc700) | Yes | Tiny C subset (no for, switch, struct, preprocessor). Outputs ELF for elf\_loader. MIT. Reusable Xtensa emitter and ELF writer. |
| [TCC](https://bellard.org/tcc/) | Not yet | C89 and much of C99, \~100 KB. No Xtensa back end. Basis of the current plan. |
| [Eigen Compiler Suite](https://github.com/EigenCompilerSuite) | Unknown | Oberon and C++, with an Xtensa LX6 back end. Unknown: on-device size, LX7 support, ELF output. |
| lcc, chibicc | Not yet | C front ends that emit assembly text; need an Xtensa back end and assembler. |

Also checked and rejected: Esp32-gcc (host tool, CALL0 ABI), QBE (64-bit only), MicroPython viper (mostly bytecode), mcp\_forth (untyped), esp32-oberon-compiler (stalled), PicoC, Umka and WebAssembly (not native).

Fallback: an RP2350 board with 8 MB PSRAM (e.g. Adafruit Feather RP2350) in ARM mode, where a [TinyCC fork](https://github.com/matgla/tinycc) already compiles C on the board and outputs ELF. It lacks Wi-Fi, an SD slot and elf\_loader.

## Open questions

- [ ] Final path.
