# Loader

Part of the kernel. See [design.md](../../design.md) for the overview.

Loads a program's ELF file into memory and links it to the kernel. Interface: `src/kernel/loader.h`. Code: `src/kernel/loader/`.

Related: [processes](processes.md) (`proc_spawn_file` runs a loaded program and frees it), [syscalls](syscalls.md) (the exported symbols are the ABI).

## Now

- `loader_load(path, &image, &entry)` and `loader_free(image)`, on top of Espressif's `elf_loader` managed component (`src/main/idf_component.yml`, downloaded into `src/managed_components/`, pinned by `src/dependencies.lock`).
- The file is read through the VFS (`fopen`/`fseek`/`fread` behind elf\_loader's `elf_source_t`), so `/rom` and `/sd` work alike.
- Code and data load into **PSRAM** (`CONFIG_ELF_LOADER_LOAD_PSRAM`). On the S3 the code is copied through the data bus and run through its instruction-bus alias. Each spawn loads its own copy.
- **Symbols.** elf\_loader's own tables are off (`sdkconfig.defaults`); our resolver looks names up in one table, generated at build time from `src/kernel/loader/symbols.txt` by `symbols.cmake`. A line `sin` passes newlib's function through; `exit proc_exit` maps a name to a kernel function. The generated C declares each target under an asm label (`extern char symbol_3 __asm__("sin")`), so no header or compiler built-in clashes, and a target the firmware lacks fails the link.
- Errors: `-ENOENT` (or another errno from `fopen`), `-ENOEXEC` (not an ELF, a directory, no entry point, or constructors/destructors), `-ENOSYS` (an unexported symbol; elf\_loader and our resolver name it on the debug console), `-ENOMEM`, `-EIO`.
- `loader_symbols.c` (the lookup) is plain C with host tests.

## Programs

- Each folder `src/rom/<name>/` is a program: `src/main/rom.cmake` compiles its `.c` files with the firmware's cross-compiler into `/rom/<name>`. Flags: `-std=gnu23 -Os -mlongcalls -fPIC`, linked `-shared -nostdlib -nostartfiles -e main --gc-sections` with only `-lgcc` (the compiler's own helpers, e.g. double arithmetic), then stripped. Nothing from ESP-IDF: programs see the toolchain's standard C headers (newlib, the same C library as the firmware).
- After linking, `src/main/check_program.cmake` compares the program's undefined symbols (`nm -u`) with `symbols.txt` and fails the build naming any missing one.
- `src/programs/rodata_align.c` is linked into every program to work around an elf\_loader 2.1.0 bug: it rounds `.text` up to whole words and maps those bytes as code, so a `.rodata` starting right after an unaligned `.text` was read through the instruction bus (LoadStoreError on byte reads; seen with `hello`). One word-aligned constant makes the whole `.rodata` word-aligned.
- Programs are 1.5–2 KB each. The unstripped ELF (`build/.../programs/<name>.debug`) keeps symbols for reading backtraces.

## Open questions

- [ ] Sharing loaded code between processes running the same program (load once, count users). Each spawn loads its own copy for now.
- [ ] Constructors/destructors (`.init_array`): refused now; they would need running in the process's task.
- [ ] An API version programs can check and the loader can enforce ([syscalls](syscalls.md)).
- [ ] Report the `.text` rounding bug to elf\_loader upstream, and drop `rodata_align.c` once fixed.
