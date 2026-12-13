# Memory

Part of the kernel. See [design.md](../../design.md) for the overview.

- Internal RAM (\~512 KB, fast) holds the OS, drivers and task stacks. The 8 MB PSRAM holds programs and their data.
- malloc and free go through the OS API, so each allocation belongs to a process.
- Programs also get a fast allocator for internal RAM. It returns an error when that RAM runs out; the program decides whether to fall back to malloc.
- Protection: the S3 cannot isolate processes. The OS trusts programs: a stray write into the kernel's or another process's memory goes unnoticed. What the kernel does catch is a CPU fault in a program (bad pointer, illegal instruction, divide by zero): it ends only that process (task 6.1, [processes](processes.md), "Crash isolation"). A stack overflow still halts the chip. Stack guards and heap checks may be added later.

Related: [processes](processes.md).

## Now

Interface: `kernel/mem.h`. Code: `kernel/mem/`.

- **Tracked blocks.** `mem_alloc(list, kind, size)` puts a 24-byte header (magic, kind, list links, owner, size) before each block and links it into the owner's `mem_list_t`; `mem_free_all(list)` frees them all at once. `mem_release`/`mem_realloc` refuse a pointer that is not a live block of that list (`mem_owns`). The list keeps the bytes in use per kind. The module knows nothing of processes: the caller keeps one list per owner and serializes the calls (proc does it under its table lock).
- **Kinds.** `MEM_PSRAM` (programs' `malloc`, `calloc`, `realloc`, `strdup`) and `MEM_FAST`, internal RAM (programs' `ace_malloc_fast`, declared in `sdk/include/ace.h`). `MEM_FAST` refuses an allocation that would leave less than `MEM_FAST_RESERVE` (64 KB) of internal RAM free, so a program can't starve the kernel and new task stacks (checked, then allocated: another task can slip in between). `realloc` keeps a block's kind; `free` works on both.
- `mem.c` is plain C with host tests (`test/test_mem.c`, a fake raw allocator); `mem_raw_esp.c` is the ESP-IDF heap under it (`heap_caps_malloc`).
- The kernel itself still uses plain `malloc`. Memory newlib takes for a program on its own (a `FILE`'s buffer) is the kernel heap, freed by `fclose`.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-04, Per-process memory.** Tracked blocks: a program's `malloc`/`calloc`/`realloc`/`free`/`strdup` are kernel wrappers that link each block into its process's list; the kernel frees the list when the process ends. They allocate in PSRAM; `malloc_fast` allocates in internal RAM, keeps a 64 KB reserve for the kernel, and its blocks are released with plain `free`. Why: no size limit per process (unlike a private heap each), simple, and usage per process is free to show.
- **2026-12-04, mem module.** New `mem` module (`mem.h`, `kernel/mem/`): tracked allocation on an owner list, no knowledge of processes; proc keeps one list per process. Why: host-testable mechanism, kept apart from the process table.

## Open questions

- [x] How to hook ESP-IDF's panic handling so a crashing process is killed instead of rebooting the chip: a handler per exception cause (`xt_set_exception_handler`) that rewrites the exception frame (task 6.1, DECISIONS 2026-12-06).
- [x] Name of the fast allocator: `malloc_fast`, renamed `ace_malloc_fast` (DECISIONS 2026-12-05, `<ace.h>` naming).
