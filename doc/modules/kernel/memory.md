# Memory

Part of the kernel. See [design.md](../../design.md) for the overview.

- Internal RAM (\~512 KB, fast) holds the OS, drivers and task stacks. The 8 MB PSRAM holds programs and their data.
- malloc and free go through the OS API, so each allocation belongs to a process.
- Programs also get a fast allocator for internal RAM. It returns an error when that RAM runs out; the program decides whether to fall back to malloc.
- Protection: the S3 cannot isolate processes. The OS trusts programs. Goal (not done yet, `doc/TASKS.md` 2.7): catch CPU faults in a program and kill only that process instead of rebooting. Stack guards and heap checks may be added later.

Related: [processes](processes.md).

## Now

Interface: `src/kernel/mem.h`. Code: `src/kernel/mem/`.

- **Tracked blocks.** `mem_alloc(list, kind, size)` puts a 24-byte header (magic, kind, list links, owner, size) before each block and links it into the owner's `mem_list_t`; `mem_free_all(list)` frees them all at once. `mem_free`/`mem_realloc` refuse a pointer that is not a live block of that list (`mem_owns`). The list keeps the bytes in use per kind. The module knows nothing of processes: the caller keeps one list per owner and serializes the calls (proc does it under its table lock).
- **Kinds.** `MEM_PSRAM` (programs' `malloc`, `calloc`, `realloc`, `strdup`) and `MEM_FAST`, internal RAM (programs' `ace_malloc_fast`, declared in `src/programs/include/ace.h`). `MEM_FAST` refuses an allocation that would leave less than `MEM_FAST_RESERVE` (64 KB) of internal RAM free, so a program can't starve the kernel and new task stacks (checked, then allocated: another task can slip in between). `realloc` keeps a block's kind; `free` works on both.
- `mem.c` is plain C with host tests (`test/test_mem.c`, a fake raw allocator); `mem_raw_esp.c` is the ESP-IDF heap under it (`heap_caps_malloc`).
- The kernel itself still uses plain `malloc`. Memory newlib takes for a program on its own (a `FILE`'s buffer) is the kernel heap, freed by `fclose`.

## Open questions

- [ ] How to hook ESP-IDF's panic handling so a crashing process is killed instead of rebooting the chip.
- [x] Name of the fast allocator: `malloc_fast`, renamed `ace_malloc_fast` (DECISIONS 2026-12-05, `<ace.h>` naming).
