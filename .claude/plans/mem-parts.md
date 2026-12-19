# Plan 9.28a: `ace_mem_parts`, the memory split into named parts

## Goal

A kernel call that splits one memory (SRAM, PSRAM or flash) into named parts with their size
and kind (used, fragmented, free), for the Settings Memory page (9.28b, `plans/settings-memory.md`)
and Lua. Effort M. Model Opus (heap walk, process table under its lock).

## Decisions

DECISIONS "Memory page and ace_mem_parts (9.28)" in `.claude/modules/apps/settings.md` holds the
choices and why (the parts of each memory, the 4 KB fragmentation rule, the call's shape). What the
code needs beyond it:

```c
// sdk/include/ace/mem.h (added below ace_mem_info)
enum { ACE_MEM_SRAM, ACE_MEM_PSRAM, ACE_MEM_FLASH };
enum { ACE_MEM_USED, ACE_MEM_FRAGMENTED, ACE_MEM_FREE };
#define ACE_MEM_PARTS_MAX 8
#define ACE_MEM_NAME_MAX 16          // name[] size, NUL included
typedef struct {
    char name[ACE_MEM_NAME_MAX];     // "Programs", "Fragmentation", ...
    size_t bytes;
    int kind;                        // ACE_MEM_USED, _FRAGMENTED, _FREE
} ace_mem_part_t;
int ace_mem_parts(int memory, ace_mem_part_t *out, int max);
```

- Returns how many parts it filled (at most `max`; `max` <= 0 fills none and returns 0), -1 with
  errno `EINVAL` (unknown `memory`) or `EFAULT` (`out` NULL with `max` > 0).
- Parts and order (names exactly these; "pile order" = the order of the array):
  - SRAM: `System`, `Kernel`, `Programs`, `Stacks`, `Fragmentation`, `Free`.
  - PSRAM: `Programs`, `Stacks`, `RAM drive`, `Kernel`, `Fragmentation`, `Free`.
  - Flash: `Boot`, `Settings`, `Firmware`, `Firmware room`, `ROM disk`, `ROM disk room`
    (the two rooms are `ACE_MEM_FREE`, the rest used).
  - A part of 0 bytes is still listed (the page keeps stable colors by position).
- Arithmetic (per heap; T = the chip's size, HT = the heap's total, FS/FB = free bytes in blocks
  under/at least 4 KB from the walk, U = HT - FS - FB):
  - SRAM: T = 512 KB (ESP32-S3; a named constant), System = max(0, T - HT),
    Kernel = max(0, U - Programs - Stacks).
  - PSRAM: T = `esp_psram_get_size()`, Kernel = max(0, T - HT) + max(0, U - Programs - Stacks - RAM drive).
  - Fragmentation = FS, Free = FB. The figures are taken at slightly different moments; clamping
    at 0 is enough (the page scales by the larger of the sum and the total, as the card's map does).
  - Programs = for every live process, its blocks of that kind (`mem.used[kind]`) plus one
    `mem` block header per block (add a block count per kind to `mem_list_t`, kept by
    `mem_alloc`/`mem_release`/`mem_free_all`), plus, for PSRAM, `image_size`
    (`kernel/proc/proc_table.c:188` already adds it for `ps`; `proc_dl.c:26` counts loaded modules in it).
  - Stacks = the sum of live program threads' `stack_size` (`kernel/proc/proc.c:47`), split by where
    the stack went: internal when `stack_size <= STACK_INTERNAL_MAX`, else PSRAM (`proc.c:443`).
  - RAM drive = the `/tmp` block's size (`fs_ram.c:96` allocates it in PSRAM; `fs_ram_info`,
    `kernel/fs/fs_ram.h:11`, or a new `fs_ram_bytes()` if `fs_mount_t` lacks the size), 0 with no drive.
  - Flash: Boot = 0 .. the first partition (0x9000, from the table, not a constant), Settings = the
    sum of `data` partitions other than `rom` (nvs, phy_init), Firmware = the running app's image
    length (`esp_image_get_metadata` on the factory partition, or the app's end as ESP-IDF gives it),
    Firmware room = partition size - Firmware, ROM disk = the `/sys` image's length (`fs_rom.c`
    reads its header; find where the image's size is known), ROM disk room = partition size - it.
    Flash total = `spi_flash` chip size (16 MB); a gap between partitions or after the last one, if
    any, goes into the room before it. Computed once (it does not change while running) and cached.

## Steps

1. **mem module, the walk** (`kernel/mem.h`, `kernel/mem/mem_raw_esp.c`): add
   `void mem_heap_free_split(mem_kind_t kind, size_t small_below, size_t *small, size_t *big)`
   on `heap_caps_walk` with the same caps as `mem_heap_info` (`mem_raw_esp.c:7-8`). The walker
   callback only adds numbers (it runs with the heap locked: no allocation, no logging, no other
   lock). Add the per-kind block count to `mem_list_t` and keep it in `mem.c`; host tests in
   `kernel/mem/test/` for the count (alloc, realloc, release, free_all).
2. **proc totals**: `void proc_mem_totals(size_t programs[MEM_KINDS], size_t stacks[MEM_KINDS])`
   under the process table's lock, over live processes and their threads (look at how
   `proc_table.c` fills rows for `ace_proc_list` and follow it). Release the lock before the heap walk.
3. **Assembly, host-testable**: a pure function (new `kernel/proc/proc_memparts.c` + `.h`, or in the
   mem module if it fits better: plain C, no ESP-IDF) that takes the measured figures (a struct
   of T, HT, FS, FB, programs, stacks, ramdisk) and the memory, and fills the parts as above.
   Flash assembly likewise from a list of partitions (offset, size, type, name) and the two image
   lengths. Add the file to `kernel/main/CMakeLists.txt` and to `make test`.
4. **The call**: `proc_ace_mem_parts` next to `proc_ace_mem_info` (`kernel/proc/proc_ace.c:140`):
   validate, measure, assemble, copy at most `max`. Header `sdk/include/ace/mem.h`, symbol line in
   `sdk/symbols.txt` (next to line 246), ABI list in `.claude/modules/kernel/syscalls.md` if it lists
   calls there.
5. **Lua** (`programs/lualib/ace.so/ace.c`, next to `l_mem_info` at line 104):
   `ace.mem_parts("sram"|"psram"|"flash")` -> array of `{name=, bytes=, kind="used"|"fragmented"|"free"}`;
   a bad name raises a Lua argument error; a failing call gives `nil, message, errno` (as `mem_info`).
6. **Docs**: `doc/developer/ace/ace-mem.md` (the call, the parts of each memory and what each
   holds, the 4 KB rule, the errors), `doc/developer/lua/lua-ace.md` (`mem_parts`),
   `doc/internals/memory.md` (one paragraph: where the parts come from, link to ace-mem).
   `.claude/modules/kernel/memory.md` Code map: the new walk function and the assembly file.

## Tests

- Host (`make test`), assembly:
  - SRAM and PSRAM: the parts in order with the names above; sum of parts = T when the figures are
    consistent; Kernel clamped to 0 when Programs + Stacks exceed U; System clamped when HT > T;
    PSRAM Kernel includes T - HT; RAM drive 0 with no drive.
  - Flash: the real table (`kernel/partitions.csv`: Boot 36 KB, Settings 28 KB, rooms = partition
    minus image), a table with a gap, image length larger than its partition (room 0, not negative).
  - `max` smaller than the number of parts fills `max` and returns `max`; `max` 0 returns 0.
- Host, mem: block counts per kind after alloc/realloc/release/free_all.
- Board (`test/board/lua.t`, next to the `mem_info` check; and C in `programs/tests/acetest/acetest.c:219`
  next to `ace_mem_info`'s):
  - each memory gives 6 parts with the expected names; `ace_mem_parts(99, ...)` is EINVAL; NULL out is EFAULT.
  - SRAM and PSRAM: Fragmentation + Free equals `ace_mem_info`'s free within 64 KB (taken a moment apart).
  - PSRAM Programs grows by at least 1 MB while a Lua script holds a 1 MB string (or acetest a
    1 MB malloc), and drops back after.
  - RAM drive part equals the `/tmp` size the RAM drive reports (skip if no drive).
  - Flash: parts sum to 16 MB; Firmware > 0, ROM disk > 0.
- `make examples-test` if the doc page has examples.

## Open

- The walk's lock time on a busy PSRAM heap (thousands of blocks) is not measured: log it once at
  DEBUG level in the call and note the figure in the commit message; if over ~2 ms, say so to Andre.
- Kernel memory that newlib or ESP-IDF take for a program (a `FILE` buffer) counts as Kernel, as the
  memory doc already says.
