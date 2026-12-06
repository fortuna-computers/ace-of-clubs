# Loader

Part of the kernel. See [design.md](../../design.md) for the overview.

Loads a program's ELF file into memory and links it to the kernel. Interface: `src/kernel/loader.h`. Code: `src/kernel/loader/`.

Related: [processes](processes.md) (`proc_spawn_file` runs a loaded program and frees it), [syscalls](syscalls.md) (the exported symbols are the ABI).

## Now

- `loader_load(path, &image, &entry)`, `loader_stack_size(image)` (the stack the program declares, 0 if none), `loader_image_size(image)` (PSRAM bytes, for `ps`; reads elf_loader's two blocks, `ptext` and `pdata`, so it depends on the S3's bus-address-mirror layout) and `loader_free(image)`, on top of Espressif's `elf_loader` managed component (`src/main/idf_component.yml`, downloaded into `src/managed_components/`, pinned by `src/dependencies.lock`).
- The file is read through the VFS (`fopen`/`fseek`/`fread` behind elf\_loader's `elf_source_t`), so `/rom` and `/sd` work alike.
- Code and data load into **PSRAM** (`CONFIG_ELF_LOADER_LOAD_PSRAM`). On the S3 the code is copied through the data bus and run through its instruction-bus alias. Each spawn loads its own copy.
- **Symbols.** elf\_loader's own tables are off (`sdkconfig.defaults`); our resolver looks names up in one table, generated at build time from `sdk/symbols.txt` by `src/kernel/loader/symbols.cmake`. A line `sin` passes newlib's function through; `exit proc_exit` maps a name to a kernel function. The generated C declares each target under an asm label (`extern char symbol_3 __asm__("sin")`), so no header or compiler built-in clashes, and a target the firmware lacks fails the link.
- **`environ`** is the one name resolved per program: to a variable inside its image (`loader_environ(image)`), which proc keeps pointing at the process's environment; one kernel variable could not serve every process. Loads take turns (a mutex), since elf\_loader's resolver gets no context and `find_symbol` needs to know which image is loading.
- Errors: `-ENOENT` (or another errno from `fopen`), `-ENOEXEC` (not an ELF, a directory, no entry point, or constructors/destructors), `-ENOSYS` (an unexported symbol; elf\_loader and our resolver name it on the debug console), `-ENOMEM`, `-EIO`.
- **Declared stack.** Before handing the file to elf\_loader, `loader_stack.c` reads the program headers and keeps the `p_memsz` of `PT_GNU_STACK`, which GNU ld writes for `-z stack-size=N` (musl reads the same field for its thread stacks). proc applies the default and the limits ([processes](processes.md)).
- `loader_symbols.c` (the lookup) and `loader_stack.c` are plain C with host tests.

## Programs

- Programs are built with the **program SDK** (`sdk/`, see `sdk/README.md`): `sdk/ace-program.cmake` (the firmware's `src/main/rom.cmake` and outside CMake projects) and `sdk/ace.mk` (make), the same recipe twice; `make test` builds `sdk/example` with both and fails if the two files differ. Each folder `src/rom/<name>/` is a program: `rom.cmake` calls `ace_program()` on its `.c` files (with `-Werror`) into `/rom/<name>`. Flags: `-std=gnu23 -Os -mlongcalls -fPIC`, linked `-shared -nostdlib -nostartfiles -e main --gc-sections -Bsymbolic` with only libgcc (the compiler's own helpers, e.g. double arithmetic), then stripped. `-Bsymbolic` binds a program's calls to its own global functions at link time; without it they stay dynamic relocations by name, which our resolver would look up in the kernel's table first (Lua's `luaopen_*` were). libgcc is a copy made by the SDK without `.eh_frame`: GNU ld 2.45 (esp-15.2.0) crashes with "double free or corruption" on the `R_XTENSA_PDIFF32` relocations in it when linking a shared object (hit by `__divdi3`, `__moddi3`, `__udivdi3`, which Lua needs); unwind info is never used on the board.
- **Stack size.** A program needing more than the 8 KB default asks for it (`STACK_SIZE` in `ace_program()`, `ACE_STACK_SIZE` in `ace.mk`; for `/rom`, a line in `rom.cmake`: `set(program_stack_size_lua 65536)`), turned into `-z stack-size=N -z noexecstack` (the latter silences ld's warning about libgcc's objects lacking `.note.GNU-stack`). Nothing from ESP-IDF: programs see the toolchain's standard C headers (newlib, the same C library as the firmware), plus `sdk/include/` (`<ace.h>`, `<ace/AREA.h>`, `<termios.h>`, `<sys/ioctl.h>`).
- After linking, `sdk/check_program.cmake` compares the program's undefined symbols (`nm -D -u`) with `sdk/symbols.txt` and fails the build naming any missing one; the stripped file gets its name only after the check passes, so a failed build is retried.
- `sdk/rodata_align.c` is linked into every program to work around an elf\_loader 2.1.0 bug: it rounds `.text` up to whole words and maps those bytes as code, so a `.rodata` starting right after an unaligned `.text` was read through the instruction bus (LoadStoreError on byte reads; seen with `hello`). One word-aligned constant makes the whole `.rodata` word-aligned. Kept as a permanent workaround (not reported upstream).
- Small programs are 1.5–2 KB each; `lua` is about 176 KB. The unstripped ELF (`build/.../programs/<name>.debug`) keeps symbols for reading backtraces.

## Why each spawn has its own copy

Xtensa has no real position-independent code. Instructions are 2–3 bytes, so a 32-bit address is kept in a *literal pool* inside `.text` and fetched with `l32r` (PC-relative). `-fPIC` only makes the pool's *location* relative; at load time elf\_loader writes **absolute** addresses into it: kernel functions, `.rodata`, and the program's globals (`.data`/`.bss`). One copy of the code therefore points at one copy of the globals. Linux shares code through a per-process GOT plus per-process virtual addresses; no-MMU systems use FDPIC (a data-base register). The S3 has neither per-process address spaces nor an FDPIC GCC port. Sharing would be safe only for programs without globals, and programs are ~2 KB against 8 MB PSRAM, so we don't share for now (DECISIONS, 2026-12-04).

## Open questions

- [ ] Code sharing, deferred: revisit if memory gets tight. Likely option then: share the image only for programs with no `.data`/`.bss` (load once, count users).
- [ ] Shared libraries (future): a library ELF (e.g. readline, graphics helpers) loaded once and used by many programs, its symbols resolved like kernel exports. Same literal-pool limit as above: a library's code points at one copy of its globals, so a shared library must keep no per-process state in globals (state goes in caller-owned structs), or each process gets its own copy. Open: how a program names the libraries it needs (`DT_NEEDED`?), and load/unload with a use count.
- [ ] Constructors/destructors (`.init_array`): refused now; they would need running in the process's task.
- [ ] An API version programs can check and the loader can enforce ([syscalls](syscalls.md)).
