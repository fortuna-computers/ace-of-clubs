# 16.58a Shared libraries: the loader

## Goal
The loader loads the shared libraries a program (or a `dlopen`ed module) names in its `DT_NEEDED`
entries, one copy per process, and binds names through them. First use of `DT_NEEDED` with
elf_loader: this task is also the smoke test (step 1).

## Decisions
`.claude/modules/kernel/loader.md`, decision "Shared libraries (16.58)". What the code needs beyond it:
- The libraries belong to the **program's image**: `loader_image_t` gets a list of loaded
  libraries (path, image, the list of its own dependency images in load order). `loader_load`
  fills it; `loader_load_module` adds to the program's list (its `program` argument loses its
  `const`); `loader_free(program)` frees them last. proc's module list stays as it is
  (`kernel/proc/proc_dl.c`); proc frees modules, then the program (`loader_free`) already.
  This keeps `loader.h` nearly unchanged; the additions are:
  - `bool loader_library_code_address(const loader_image_t *program, uintptr_t addr, const char **path, uintptr_t *elf_addr);`
    for backtraces (`kernel/proc/proc_fault.c:88` and `:171` call it after `proc_dl_code_address`).
  - `loader_image_size(program)` (`kernel/loader/loader.c:236`) adds its libraries' sizes.
- `DT_NEEDED` reader: `kernel/loader/loader_needed.c/.h`, plain C like `loader_stack.c` (same
  `read(ctx, offset, buf, len)` source), host-tested: finds `PT_DYNAMIC`, walks its `DT_NEEDED`
  entries and `DT_STRTAB` (a vaddr: map it to a file offset through the `PT_LOAD` headers) and
  returns the names in order. Limits: `LOADER_NEEDED_MAX 8` names per image, names under
  `LOADER_NAME_MAX`; more is `-ENOEXEC`.
- Resolution (`find_symbol`, `loader.c:71`), now with a "scope": the list of library images the
  image being loaded may see, in order. Program: its libraries breadth-first in `DT_NEEDED` order,
  then the kernel. Library: its own dependencies, then the kernel. Module: the program's exports
  (as now), then the libraries the module needs, then the kernel. `environ` stays the program's.
- Load order: depth-first, dependencies before the image that needs them (elf_loader binds at
  load). A library already in the program's list is reused, not reloaded. A library whose load is
  in progress when it is needed again is a cycle: `-ENOEXEC`, logged with both names.
- `load_lock` is a mutex held for one `load()`: loading a library from inside a load must not
  take it twice. Read every `DT_NEEDED` and load the libraries **before** taking the lock for the
  image itself, or make the lock recursive (`xSemaphoreCreateRecursiveMutexStatic`); pick the one
  that keeps `loading`/`loading_program` simple, say which in the commit.
- Errors: a missing library `-ENOENT`, logged `ESP_LOGE("%s: needs %s: not found", path, name)`;
  for `loader_load_module`, `missing` gets `"<name>: not found"` so proc_dl's `dlerror` reads
  `libdltest.so.1: not found (needed by /sys/tests/dlmod.so)` (check how `proc_dl.c` builds the
  undefined-symbol message today and follow it).

## Steps
1. **Smoke test.** Add a minimal `ace_library(name SOURCES ... [NEEDS lib...])` to
   `sdk/ace-program.cmake` (firmware build only for now; `ace.mk` comes in 16.58b): links
   `-shared -nostdlib -nostartfiles -Wl,-Bsymbolic -Wl,--exclude-libs,ALL -Wl,-soname,<name>`,
   with `rodata_align.c` and libgcc, strips like `ace_link`, no `-e`. Build
   `programs/tests/libdltest/` (two functions, one calling a kernel function, one keeping a
   counter in a global) into `/sys/lib/libdltest.so.1`, and link `dltest` against it
   (`-L<dir> -l:libdltest.so.1`). Check with `readelf -d` that `dltest` has the `DT_NEEDED`.
   Load `dltest` on the board with only the loader change of step 3; log the relocations that
   fail. **If elf_loader refuses the program or the library, stop and report to Andre.**
2. `loader_needed.c` and its host tests (`kernel/loader/test/`): no `PT_DYNAMIC`, no `DT_NEEDED`,
   three names in order, a name past the string table, too many names, `DT_STRTAB` outside
   every `PT_LOAD`. Make the fixture ELFs with the host compiler or as byte arrays (see how
   `loader_stack.c`'s tests do it).
3. `loader.c`: the library list, recursive loading, the scope in `find_symbol`, cycles, errors,
   `loader_image_size`, `loader_library_code_address`; proc_fault uses it.
4. `rom.cmake`: `/sys/lib` is a directory of the ROM disk (`rom_subdirs`), packed like `tests`.
5. Tests on the board, in `dltest` (it already prints one line per failed check):
   - calls into `libdltest`, and the library's global counts per process (two `dltest` runs at
     once, or `dltest` spawning itself, each sees its own count);
   - a module `programs/tests/dlmod.so/` that needs `libdltest.so.1`, `dlopen`ed by `dltest`: it
     shares the program's copy (the counter the program bumped is seen by the module);
   - a missing library: a test program `dlmissing` linked against a library not put in the ROM
     (or a hand-made `DT_NEEDED`): spawning it fails, `sh` prints ENOENT; a module needing a
     missing library: `dlerror` names it;
   - a library calling a library (`libdltest2.so.1` needs `libdltest.so.1`).
   `programs.t:15` already runs `dltest`; add the `dlmissing` line there. `ps` size and a
   backtrace inside a library: one `crash` case if `crash.t` makes that cheap, else a hand check
   in COVERAGE.
6. Docs: `doc/internals/processes.md` (loading: libraries, order, errors),
   `doc/developer/posix/dlfcn.md` (modules may need libraries; the new `dlerror` text); the module
   file's "Modules (`dlopen`)" and Code map lines in `.claude/modules/kernel/loader.md`;
   `COVERAGE.md` for the new checks.

## Open
- None known. Whether `--exclude-libs,ALL` is enough to keep libgcc's names out of the library's
  exports: check with `nm -D --defined-only`.
