# loader.h

Loader: loads a program's ELF file into memory and links it to the kernel.

A program is a position-independent ELF (built from programs/<name>/ by
main/rom.cmake) that names the C library and kernel functions it calls.
Loading places its code and data in PSRAM, resolves those names through the
kernel's symbol table (sdk/symbols.txt, the system-call ABI) and finds
main(). Each load is a separate copy; nothing is shared between processes.

A program, a library or a module may need shared libraries (DT_NEEDED
entries; a name without / is /sys/lib/<name>): they are loaded first, one
copy per process, kept with the program's image and freed with it
(.claude/modules/kernel/loader.md "Shared libraries (16.58)").

A module (a shared object such as a Lua C module, .claude/modules/kernel/loader.md)
is loaded into a program's process the same way, its names resolved against
the program's exported functions first, then the kernel's table.

Errors are returned as negative errno values.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`loader_load`](#loader_load)
- [`loader_load_module`](#loader_load_module)
- [`loader_find_function`](#loader_find_function)
- [`loader_code_address`](#loader_code_address)
- [`loader_library_code_address`](#loader_library_code_address)
- [`loader_image_size`](#loader_image_size)
- [`loader_stack_size`](#loader_stack_size)
- [`loader_environ`](#loader_environ)
- [`loader_free`](#loader_free)

## Types and constants

```c fragment
typedef struct loader_image loader_image_t;   // a loaded program or module
```

Longest symbol name loader_load_module reports, with its terminating NUL.

```c fragment
#define LOADER_NAME_MAX 64
```

## loader_load

### Synopsis

```c fragment
int loader_load(const char *path, loader_image_t **image, proc_main_t *entry);
```

### Description

Load the ELF file at path (absolute), and the libraries it needs. On
success returns 0, the image in *image and its main() in *entry. Errors:
-ENOENT (or another errno from opening the file or a library it needs; the
debug console names the library), -ENOEXEC (not a program this kernel can
run, or a dependency cycle), -ENOSYS (it uses a symbol neither its
libraries nor the kernel export; the debug console names it), -ENOMEM.

## loader_load_module

### Synopsis

```c fragment
int loader_load_module(const char *path, loader_image_t *program,
                       loader_image_t **module, char *missing, size_t missing_size);
```

### Description

Load the module at path (absolute) for program (NULL: a process with no
loaded program, which sees only the kernel and can hold no libraries).
The libraries it needs join the program's. Same errors as loader_load;
missing (missing_size bytes, may be NULL) gets, on -ENOSYS, the first
name neither program, its libraries nor the kernel has, and on a missing
library "<name>: not found". Free it with loader_free before program.

## loader_find_function

### Synopsis

```c fragment
void *loader_find_function(const loader_image_t *image, const char *name);
```

### Description

The address of the global function name that image (a program or a module)
defines, or NULL. Only functions: elf_loader keeps no other symbols.

## loader_code_address

### Synopsis

```c fragment
bool loader_code_address(const loader_image_t *image, uintptr_t addr, uintptr_t *elf_addr);
```

### Description

Whether addr (an instruction address, as in a backtrace) is in the
image's code; if so, *elf_addr (may be NULL) gets the matching address
in its ELF file, for addr2line on the unstripped copy. Only reads the
image: safe in a CPU exception handler.

## loader_library_code_address

### Synopsis

```c fragment
bool loader_library_code_address(const loader_image_t *program, uintptr_t addr,
                                 const char **path, uintptr_t *elf_addr);
```

### Description

Whether addr (an instruction address) is in the code of one of program's
libraries; if so, *path (may be NULL) gets the library's file and
*elf_addr (may be NULL) the address in it. Safe in a CPU exception handler.

## loader_image_size

### Synopsis

```c fragment
size_t loader_image_size(const loader_image_t *image);
```

### Description

Bytes the image takes in PSRAM (code and data); a program's count includes
its process's libraries.

## loader_stack_size

### Synopsis

```c fragment
size_t loader_stack_size(const loader_image_t *image);
```

### Description

The stack size in bytes the program declares (the p_memsz of its
PT_GNU_STACK program header, set by linking with -z stack-size=N); 0 when
it declares none.

## loader_environ

### Synopsis

```c fragment
char ***loader_environ(loader_image_t *image);
```

### Description

The address of the program's `environ` variable. Each image has its own
(the loader resolves the name to it), NULL until the caller sets it; the
proc module keeps it pointing at the process's environment.

## loader_free

### Synopsis

```c fragment
void loader_free(loader_image_t *image);
```

### Description

Free a loaded image (a program: and its libraries, after it). Its code
must not be running any more.
