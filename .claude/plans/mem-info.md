# Plan 9.4g1: `ace_mem_info`, system memory for programs

## Goal
Let a program read how much memory the system has and has free: a new SDK header `<ace/mem.h>`
with one call, its Lua binding, its doc page and tests. Feeds the Settings app's Processes page
(9.4g2, `plans/settings-processes.md`). Kernel + SDK layer only; no Settings code here.

## Decisions
DECISIONS "Processes page and ace_mem_info (9.4g)" in `.claude/modules/apps/settings.md`, and
"Heap query for programs" in `.claude/modules/kernel/memory.md`. What the code needs beyond them:

```c
// sdk/include/ace/mem.h
typedef struct {
    size_t total;      // bytes the heap has
    size_t free;       // bytes free now
    size_t largest;    // the largest free block: the biggest single malloc that can succeed
    size_t min_free;   // the lowest `free` has been since boot
} ace_heap_info_t;

typedef struct {
    ace_heap_info_t internal;   // internal RAM (ace_malloc_fast; shared with the kernel)
    ace_heap_info_t psram;      // PSRAM (malloc)
} ace_mem_info_t;

// Fill *out. -1 and EFAULT when out is NULL.
int ace_mem_info(ace_mem_info_t *out);
```

Kernel side (`kernel/mem.h`, a kernel type, not the ABI one):

```c
typedef struct { size_t total, free, largest, min_free; } mem_heap_info_t;
void mem_heap_info(mem_kind_t kind, mem_heap_info_t *out);
```

- `internal` does **not** subtract `MEM_FAST_RESERVE`: it reports the heap as it is. The doc page
  says that `ace_malloc_fast` refuses to go below 64 KB free.
- Lua: `ace.mem_info()` returns `{ internal = {total=, free=, largest=, min_free=}, psram = {...} }`.

## Steps
1. `kernel/mem.h`: declare `mem_heap_info_t` and `mem_heap_info` (comment: ESP-IDF's heap, by
   kind; the numbers can be stale by the time the caller reads them).
2. `kernel/mem/mem_raw_esp.c`: implement it with `heap_caps_get_total_size(caps)` and
   `heap_caps_get_info(&info, caps)` (`total_free_bytes`, `largest_free_block`,
   `minimum_free_bytes`), using the file's own `PSRAM_CAPS` / `FAST_CAPS` (the capabilities
   programs allocate with). Same calls as kshell's `heap` (`kernel/kshell/kshell_sys.c:26-42`),
   which stays as it is. The host test build (`test/test_mem.c`, fake raw allocator) does not
   link this file; nothing to fake.
3. `sdk/include/ace/mem.h`: the header above, with the file comment style of
   `sdk/include/ace/proc.h` (cite DECISIONS "Processes page and ace_mem_info (9.4g)").
4. `kernel/proc/proc_ace.c`: `int proc_ace_mem_info(ace_mem_info_t *out)`: NULL -> `errno =
   EFAULT`, -1; else two `mem_heap_info` calls copied field by field into the ABI type (pattern:
   `proc_ace_fs_mounts`, line 120; include `<ace/mem.h>` as the file includes the other ABI
   headers). If `proc_ace.c` checks ABI sizes for types mapped straight in, this one is copied,
   so no size check is needed.
5. `sdk/symbols.txt`: `ace_mem_info          proc_ace_mem_info`, next to `ace_proc_list`
   (line 239). Check that the SDK install copies every `sdk/include/ace/*.h` (grep the SDK's
   make/CMake for `ace/proc.h` or a glob); add the header there if it lists them by name.
6. `programs/lualib/ace.so/ace.c`: `l_mem_info` (after `l_ps`, line ~63) building the nested
   table with the file's `set_int`; on -1 `return fail(L, "mem_info")`; add `{ "mem_info",
   l_mem_info }` to `functions[]` (line 426).
7. Tests (below), docs (below), then `make` and `make test` in `kernel/`, the board run of
   `BOARD_TEST_ARGS="programs lua"` (or whichever `.t` runs acetest: grep `test/board/` for
   `acetest`).

## Tests
- `programs/tests/acetest/acetest.c`, a new block after the `ace_proc_list` checks (line ~62):
  - `ace_mem_info(NULL) == -1 && errno == EFAULT`.
  - For both heaps: `total > 0`, `free <= total`, `largest <= free`, `min_free <= free`.
  - `psram.total > 4 * 1024 * 1024` (8 MB PSRAM, part of it mapped for code/data).
  - `internal.total > 100 * 1024`.
  - Fast RAM moves: read `internal.free`, `ace_malloc_fast(32 * 1024)` (skip the check, not
    fail, if it returns NULL: the reserve), read again: free dropped by at least 32 KB;
    `free()` it, read again: free is back within 4 KB of the first reading (other tasks
    allocate meanwhile). Same for PSRAM with `malloc(256 * 1024)`.
  - Update the acetest check count wherever a `.t` file or STATUS's Notes ("`acetest` (43...")
    names it.
- `test/board/lua.t`: one command, e.g.
  `lua -e 'local m = ace.mem_info() print(m.psram.total > m.psram.free, m.internal.largest <= m.internal.free)'`
  expecting `true	true`. Follow the file's format (grep an `ace.ps` line if present; else
  the nearest `ace.` line).
- Corner cases covered: NULL out; numbers consistent with each other; numbers move with
  allocations. Not covered: min_free semantics over time (only `<= free`).

## Docs (in the same commit)
- New `doc/developer/ace/ace-mem.md` (follow `.claude/DOCUMENTATION.md` and the shape of
  `doc/developer/ace/ace-ntp.md`): intro (two heaps; internal RAM is shared with the kernel and
  `ace_malloc_fast` keeps 64 KB of it; per-process use is `ace_proc_list`), the struct, the call,
  Lua line, errors (EFAULT), a short example if `make examples-test` covers that page's kind.
- Link it: `doc/README.md` line 38 (the `ace/*.h` list, alphabetical: between `ace/i2c.h` and
  `ace/ntp.h`), `doc/developer/ace/README.md` (line ~16 list), `doc/developer/lua/lua-ace.md`
  (an `ace.mem_info()` line next to `ace.ps()`).
- `doc/internals/memory.md`: one sentence that programs read the heaps with `ace_mem_info`.
- `.claude/modules/kernel/syscalls.md` line 27: add `ace_heap_info_t`, `ace_mem_info_t` to the
  ABI types list.
- `.claude/modules/kernel/memory.md` "Now": one line on `mem_heap_info`.
- `TASKS.md`: mark 9.4g1 done, delete this plan file in the same commit.

## Open
Nothing provisional. Not done here: DMA-capable heap numbers (kshell shows them; no program
need), CPU use per process.
