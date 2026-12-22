# Memory

## What is where

| Memory | Size | Holds |
|---|---|---|
| Internal RAM | about 512 KB | the kernel, drivers, FreeRTOS, task stacks up to 16 KB (while there is room), `ace_malloc_fast` blocks |
| PSRAM | 8 MB (octal) | programs (code and data), their `malloc` blocks, pipe buffers, larger stacks, the RAM drive `/tmp` (1 MB by default, up to 4 MB, owned by the kernel) |
| Flash | 16 MB | the firmware, the `/sys` ROM disk (its own partition), settings |

The flash layout (`kernel/partitions.csv`):

| Partition | Offset | Size | |
|---|---|---|---|
| `nvs` | 0x9000 | 24 KB | ESP-IDF's settings store (the saved Wi-Fi network) |
| `phy_init` | 0xF000 | 4 KB | the radio's calibration |
| `factory` | 0x10000 | 2 MB | the firmware (the kernel, about 1.4 MB) |
| `rom` | 0x210000 | about 14 MB | the `/sys` ROM disk (the image the build writes, about 8 MB with the shared libraries of `/sys/lib`) |

PSRAM is slower than internal RAM; the chip's cache hides much of it. Three busy
processes can each take longer than they would alone, because of contention for it.

## Per-process memory

A program's `malloc`, `calloc`, `realloc` and `strdup` are kernel wrappers. Each
block gets a 24-byte header and is linked into its process's list, so:

- every block belongs to a process, and **all are freed when it ends**;
- `free` of a pointer the process does not own ends it (exit 134);
- `ps` shows each process's PSRAM and fast bytes; programs read the heaps themselves with [`ace_mem_info`](../developer/ace/ace-mem.md).

[`ace_mem_parts`](../developer/ace/ace-mem.md#ace_mem_parts) splits each memory by
use. Programs is the sum of every process's block list (bytes plus headers) and,
in PSRAM, its loaded code; Stacks the stacks of program threads, by where each went;
RAM drive the `/tmp` block. Fragmentation and Free come from walking the heap
(`heap_caps_walk`, with the heap locked: well under 1 ms) and splitting its free
blocks at 4 KB. What is left of the used heap is Kernel, and in SRAM the 512 KB
outside the heap is System. The flash parts come from the partition table and the
two images' lengths (the app's from its segment headers, `/sys`'s from its header),
read once in a kernel task: mapping flash stops the cache, which a program thread
with its stack in PSRAM may not do.

`ace_malloc_fast` allocates in internal RAM, and refuses an allocation that would
leave less than 64 KB free there, so a program cannot starve the kernel or new task
stacks. Its blocks are released with plain `free`.

## Stacks

A process's main thread gets the stack its ELF file asks for (default 8 KB, at most
1 MB); a thread gets the size `pthread_attr_setstacksize` asks for, or main's.
Stacks over 16 KB go to PSRAM. One of 16 KB or less goes to internal RAM when it
fits in the largest free block and leaves at least 32 KB of internal RAM free
(for Wi-Fi, lwIP and the kernel); otherwise it too goes to PSRAM, and the debug
console logs `proc: NAME: N-byte stack in PSRAM (internal RAM free F, largest L)`.
So a program never fails to start for want of internal RAM for its stack; it
only runs a little slower on a PSRAM stack. A stack overflow is **not** caught
per process: FreeRTOS's check halts the chip. Each process logs its stack use
when it ends (`(PSRAM)` after a small stack that went there).

## Protection

The chip cannot isolate processes. A stray write goes unnoticed. What the kernel
catches is a CPU fault (a bad pointer, an illegal instruction, a division by zero):
a handler per exception cause ends only the faulting process, as long as the fault
is in the program's own code. See [Processes](processes.md).

The kernel's own code uses plain `malloc` on its heaps; memory that newlib takes on
a program's behalf (a `FILE`'s buffer) is the kernel's, freed by `fclose`.
See [kernel-mem](modules/kernel-mem.md).
