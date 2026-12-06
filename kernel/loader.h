// Loader: loads a program's ELF file into memory and links it to the kernel.
//
// A program is a position-independent ELF (built from programs/<name>/ by
// main/rom.cmake) that names the C library and kernel functions it calls.
// Loading places its code and data in PSRAM, resolves those names through the
// kernel's symbol table (sdk/symbols.txt, the system-call ABI) and finds
// main(). Each load is a separate copy; nothing is shared between processes.
//
// A module (a shared object such as a Lua C module, .claude/modules/kernel/loader.md)
// is loaded into a program's process the same way, its names resolved against
// the program's exported functions first, then the kernel's table.
//
// Errors are returned as negative errno values.
#pragma once

#include <stdint.h>

#include "proc.h"

typedef struct loader_image loader_image_t;   // a loaded program or module

// Longest symbol name loader_load_module reports, with its terminating NUL.
#define LOADER_NAME_MAX 64

// Load the ELF file at path (absolute). On success returns 0, the image in
// *image and its main() in *entry. Errors: -ENOENT (or another errno from
// opening the file), -ENOEXEC (not a program this kernel can run), -ENOSYS
// (it uses a symbol the kernel does not export; the debug console names it),
// -ENOMEM.
int loader_load(const char *path, loader_image_t **image, proc_main_t *entry);

// Load the module at path (absolute) for program (NULL: a process with no
// loaded program, which sees only the kernel). Same errors as loader_load;
// on -ENOSYS, missing (missing_size bytes, may be NULL) gets the first name
// neither program nor the kernel has. Free it with loader_free before
// program.
int loader_load_module(const char *path, const loader_image_t *program,
                       loader_image_t **module, char *missing, size_t missing_size);

// The address of the global function name that image (a program or a module)
// defines, or NULL. Only functions: elf_loader keeps no other symbols.
void *loader_find_function(const loader_image_t *image, const char *name);

// Whether addr (an instruction address, as in a backtrace) is in the
// image's code; if so, *elf_addr (may be NULL) gets the matching address
// in its ELF file, for addr2line on the unstripped copy. Only reads the
// image: safe in a CPU exception handler.
bool loader_code_address(const loader_image_t *image, uintptr_t addr, uintptr_t *elf_addr);

// Bytes the image takes in PSRAM (code and data).
size_t loader_image_size(const loader_image_t *image);

// The stack size in bytes the program declares (the p_memsz of its
// PT_GNU_STACK program header, set by linking with -z stack-size=N); 0 when
// it declares none.
size_t loader_stack_size(const loader_image_t *image);

// The address of the program's `environ` variable. Each image has its own
// (the loader resolves the name to it), NULL until the caller sets it; the
// proc module keeps it pointing at the process's environment.
char ***loader_environ(loader_image_t *image);

// Free a loaded image. Its code must not be running any more.
void loader_free(loader_image_t *image);
