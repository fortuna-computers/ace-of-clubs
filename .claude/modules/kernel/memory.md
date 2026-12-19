# Memory

Part of the kernel. See [design.md](../../design.md) for the overview.

What lives where, per-process blocks, the fast allocator, stacks and protection, as users and programs see them: `doc/internals/memory.md`, `doc/internals/modules/kernel-mem.md`, `ace_malloc_fast` in `doc/developer/ace/ace.md`. Stack guards and heap checks may be added later.

Related: [processes](processes.md).

## Now

Interface: `kernel/mem.h`. Code: `kernel/mem/`.

- **Tracked blocks.** `mem_alloc(list, kind, size)` puts a 24-byte header (magic, kind, list links, owner, size) before each block and links it into the owner's `mem_list_t`; `mem_free_all(list)` frees them all at once. `mem_release`/`mem_realloc` refuse a pointer that is not a live block of that list (`mem_owns`). The list keeps the bytes in use per kind. The module knows nothing of processes: the caller keeps one list per owner and serializes the calls (proc does it under its table lock).
- **Kinds.** `MEM_PSRAM` (programs' `malloc`, `calloc`, `realloc`, `strdup`) and `MEM_FAST`, internal RAM (programs' `ace_malloc_fast`, declared in `sdk/include/ace.h`). `MEM_FAST` refuses an allocation that would leave less than `MEM_FAST_RESERVE` (64 KB) of internal RAM free, so a program can't starve the kernel and new task stacks (checked, then allocated: another task can slip in between). `realloc` keeps a block's kind; `free` works on both.
- `mem_heap_info(kind, out)` reads ESP-IDF's heap numbers (total, free, largest block, minimum free) for programs' `ace_mem_info`; it does not subtract the reserve.
- `mem.c` is plain C with host tests (`test/test_mem.c`, a fake raw allocator); `mem_raw_esp.c` is the ESP-IDF heap under it (`heap_caps_malloc`).
- `ace_mem_parts` (9.28a): `mem_heap_free_split` (`mem_raw_esp.c`, on `heap_caps_walk`) and `mem_list_bytes` (`mem.c`, blocks per kind times the header); `proc_table_mem_programs` (`proc_table.c`) and `proc_mem_totals` (`proc.c`, stacks by where they went); the pure assembly `kernel/proc/proc_memparts.c` (host test `proc/test/test_proc_memparts.c`); measuring and the flash task in `proc_ace.c` (`proc_ace_mem_parts`); `fs_rom_image_size`, `fs_ram_size` in `fs.h`.
- The kernel itself still uses plain `malloc`. Memory newlib takes for a program on its own (a `FILE`'s buffer) is the kernel heap, freed by `fclose`.
- **Internal RAM budget** (measured 2026-12-17 for 9.24, WM idle, kshell `heap`/`tasks`): heap total 290 KB, ~240 free at boot, 191 after Wi-Fi, 66 with the WM session (min free 28). The bulk is program stacks: every stack up to 16 KB (`STACK_INTERNAL_MAX`, `kernel/proc/proc.c:34`) is internal RAM: `wm` 16, its public-IP thread 16 (`wm_pubip.c`, uses ~2.4), `sh` 12, `notepad` 8, `telnetd` (a `services.` entry) 8, `init` ~4; the rest are kernel tasks (audio, `gfx_events`) and per-process records. Programs' own internal blocks: 104 bytes; PSRAM 7.4 of 8 MB free. Expected, not a leak. Headroom levers if it gets tight (not tasks): an 8 KB stack for the public-IP thread (-8 KB), or a lower `STACK_INTERNAL_MAX` (stacks to PSRAM, ~-60 KB).

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-04, Per-process memory.** Tracked blocks: a program's `malloc`/`calloc`/`realloc`/`free`/`strdup` are kernel wrappers that link each block into its process's list; the kernel frees the list when the process ends. They allocate in PSRAM; `malloc_fast` allocates in internal RAM, keeps a 64 KB reserve for the kernel, and its blocks are released with plain `free`. Why: no size limit per process (unlike a private heap each), simple, and usage per process is free to show.
- **2026-12-04, mem module.** New `mem` module (`mem.h`, `kernel/mem/`): tracked allocation on an owner list, no knowledge of processes; proc keeps one list per process. Why: host-testable mechanism, kept apart from the process table.
- **2026-12-13, Heap query for programs.** `mem_heap_info` (total, free, largest, min free per kind) feeds `ace_mem_info` in `<ace/mem.h>`, for the Settings Processes page: settings.md, DECISIONS "Processes page and ace_mem_info (9.4g)".

## Open questions

- [x] How to hook ESP-IDF's panic handling so a crashing process is killed instead of rebooting the chip: a handler per exception cause (`xt_set_exception_handler`) that rewrites the exception frame (task 6.1, DECISIONS 2026-12-06).
- [x] Name of the fast allocator: `malloc_fast`, renamed `ace_malloc_fast` (DECISIONS 2026-12-05, `<ace.h>` naming).
