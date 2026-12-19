# Processes and the program loader

## Processes

FreeRTOS has tasks only. The `proc` module adds **processes**: a table of up to 16
entries (zombies included), each with its own files, memory, environment, current
directory and one or more threads (each a FreeRTOS task).

- **Start.** There is no `fork`. `proc_spawn_file(path, ...)` loads an ELF file and
  starts its `main` in a new task; `posix_spawn` is the program-facing form. The
  child gets three descriptors for its standard streams (the terminal by default).
- **pids** grow from 1 and wrap; a freed pid is not reused soon.
- **Ending.** `exit` or returning from `main` ends the process. It stays a
  *zombie*, with its exit code, until its parent waits for it. Children of the
  kernel, and orphans, are freed as soon as they end. Only the parent may wait.
- **Kill.** `kill` asks a process to stop: it ends at its next terminal read or
  write (these wake every 100 ms to check). If it has not stopped after 2 seconds,
  its task is deleted by force, and a lock it held at that moment stays taken.
- **Process groups.** Each process is in a group; the terminal has a foreground
  group, and Ctrl-C stops all of it (exit 130). A shell makes each pipeline a group.
- **Waiting.** `waitpid` waits in 100 ms steps and checks for a kill between them,
  so a waiting shell can be stopped.
- **Environment.** Each process has its own `NAME=value` list, copied from its
  parent's at spawn.
- **Standard streams.** At spawn the kernel opens three `stdio` streams on the
  process's descriptors and makes them the task's own.

### Threads

A process can have threads (`pthread_create`, C11 `thrd_create`), each a task
sharing the process's memory and descriptors. When a process ends, its threads are
stopped; `exit` waits up to 2 seconds for threads that do not reach a check.
Cancellation, signals to threads and scheduling attributes are not supported.

Closing a descriptor while another thread is blocked in a call on it (a `read` on a
pipe, an `accept` on a socket) is safe, as on Linux: `close` frees the descriptor at
once, and the call that is already running keeps the file alive until it returns. It
does not wake the blocked call. Each such call holds its own reference to the file,
and the kernel lets go of those held by a thread it stops by force.

### Signals

There are none: `kill` ends its target with exit code 128 + the signal number,
and Ctrl-C ends the foreground group. A write to a pipe no one reads ends the
writer with 141.

### Crashes

An exception handler for each CPU fault cause replaces ESP-IDF's panic. When the
fault is in the program's own code (or in a module or shared library it loaded, or
a ROM C library function it called directly), the handler records the cause, the address and a few
return addresses, rewrites the exception frame, and the process ends as killed
after the debug console logs where. Exit codes: 139 for bad addresses, 132 for
illegal instructions, 135 for bus errors, 136 for a division by zero. A fault
where a kernel lock could be held halts the chip instead. See
[Getting started with the SDK](../developer/getting-started-sdk.md) for the codes.

## The loader

The loader (`kernel/loader/`) turns an ELF file into a running program with
Espressif's `elf_loader`:

1. The file is read through the VFS, so `/sys` and `/sd` work alike.
2. Code and data are copied into **PSRAM** (the code through the data bus, and run
   through its instruction-bus alias). Each spawn loads its own copy.
3. Undefined names are **resolved** by the kernel's own table, generated at build
   time from `sdk/symbols.txt`: a line `sin` passes newlib's function through, and
   `exit proc_exit` maps a name to a kernel function. A name not in the table makes
   the load fail with `ENOSYS`, and the debug console names it.
4. `environ` is resolved per program, to a variable in its own image.
5. The stack size comes from the ELF's `PT_GNU_STACK` header.

### Shared libraries

A program can use **shared libraries**: ELF files in `/sys/lib`, named with a
version (`libdltest.so.1`). Linking a program against one writes its name into the
program's `DT_NEEDED` entries; a name without `/` means `/sys/lib/<name>`, a name with
`/` is a path. At spawn the loader reads those entries and loads each library
**before** the program (and the libraries a library needs before it), because names
are bound at load time.

- **One copy per process.** Each process that needs a library loads its own copy, with
  its own globals; nothing is shared between processes, so a library saves flash, not
  PSRAM. Within a process the program, its libraries and the modules it `dlopen`s
  share one copy of each library.
- **Name lookup.** A program looks in its libraries (breadth-first, in `DT_NEEDED`
  order), then in the kernel's table. A library looks in the libraries it needs, then
  the kernel, never in the program. A module looks in the program's exported
  functions, then in every library of the process, then the kernel.
- **Functions only:** elf_loader keeps only a library's exported functions, so a
  program cannot use a library's variable.
- **Freed** with the process: after its modules and its program, the last loaded first.
- **`ps`** counts the libraries in the program's size; a crash inside one names the
  library and the offset in its file (`libdltest.so.1:0x40`).
- **Errors.** A missing library fails the spawn with `ENOENT` (sh prints
  `no such file` for the program; the debug console logs
  `<program>: needs <library>: not found`). A library that needs, through others,
  a library still loading is a cycle: `ENOEXEC`. At most 8 libraries named per file
  and 16 per process.

Before loading, the file must have the execute bit (`fs_file_mode`, [file systems](filesystems.md)), else `EACCES` (also for a folder). If it starts with `#!`, the kernel reads the line (`proc_shebang_parse`), checks the interpreter the same way (it must be an executable program, not a script) and loads the interpreter instead, with argv `interpreter [arg] script-path args...`; the process keeps the script's name. Errors: `ENOENT`, `EACCES`, `ENOEXEC` (not an ELF, no entry point, or constructors and
destructors, which are not supported, or a library cycle), `ENOSYS` (an unexported
symbol), `ENOMEM`, `EIO`. Loads take turns (a load and the libraries it needs count
as one), because elf_loader's resolver gets no context.

`dlopen` loads a module (a Lua C module) into the calling process the same way,
with its own copy, freed when the process ends. The libraries a module needs join
the process's: one it already has is reused.

Pages for the headers: [kernel-proc](modules/kernel-proc.md),
[kernel-loader](modules/kernel-loader.md).
