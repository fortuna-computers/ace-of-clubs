# Processes and threads

Part of the kernel. See [design.md](../../design.md) for the overview.

- FreeRTOS only has tasks, so the OS adds processes: a process table where each process owns its resources (files, memory, windows, sockets) and one or more threads.
- Each thread is a FreeRTOS task. Ending a thread stops only that task.
- Programs are ELF files loaded by Espressif's elf\_loader. They are standard C: main() gets argc/argv and returns an exit code.
- When a process ends, the OS stops its threads and frees everything it held, as Linux does.

Related: [memory](memory.md) (per-process allocations), [syscalls](syscalls.md) (symbol resolution at load time).

## Now (ELF programs, one task per process)

Interface: `src/kernel/proc.h`. Code: `src/kernel/proc/`.

- `proc_spawn(name, entry, argc, argv, tty, stdio)` starts `entry(argc, argv)` in a new task (8 KB stack in internal RAM, priority 1) and returns the pid. No fork/exec: without an MMU a process can't be copied cheaply. Used for kshell itself.
- Both spawns take `stdio`, the caller's three fds that become the child's 0, 1 and 2 (NULL: all three on `tty`); see [files](files.md).
- `proc_spawn_file(path, argc, argv, tty, stdio)` loads the ELF at `path` with the [loader](loader.md) and spawns its `main`; the process is named after the file. The slot owns the loaded image (`proc_rec_t.image`) and frees it with the slot (waited for, a kernel child ending, an orphan reaped), always after its task is gone.
- **Stack size.** A program declares the stack it needs in its ELF file (`-z stack-size=N`, see [loader](loader.md)); `proc_spawn_file` gives it that, at least 8 KB, at most `PROC_STACK_MAX` (1 MB; more is refused with `-ENOEXEC`). Stacks up to 16 KB are in internal RAM, larger ones in PSRAM (no measurable cost for Lua: the hot part stays in the cache). Tasks are created with `xTaskCreateWithCaps` to choose the place, so they are deleted with `vTaskDeleteWithCaps` (a task deleting itself gets a short-lived helper task from ESP-IDF to free its stack). A stack overflow can't be caught per process: FreeRTOS's canary check halts the chip. So every process logs its high-water mark when it ends (`2 lua used 4396 of 65536 bytes of stack`), which is how sizes get tuned.
- pids grow from 1 and wrap; a freed pid is not reused soon. The table holds 16 processes, zombies included (`-EAGAIN` when full).
- kshell is process 1, spawned by `app_main` (`src/main/main.c`); the programs it runs are its children. If that spawn fails, kshell runs in the boot task without processes.
- **Ending.** `proc_exit(code)` or returning from main. The process stays a **zombie** (state `EXITED`/`KILLED`, with its exit code) until the parent calls `proc_wait(pid, &code)`. Children of the kernel (pid 0), and orphans whose parent ended first, are freed as soon as they end. Only the parent may wait.
- **Kill.** `proc_kill(pid, exit_code)` asks the process to stop. It stops at its next terminal read or write (reads wake every 100 ms to check). If it hasn't stopped after 2 s, its task is deleted by force: a lock it held at that moment stays taken (logged as a warning). Exit code as asked: `PROC_EXIT_KILLED` 137 for `kill` (shell style 128 + SIGKILL), `PROC_EXIT_INTERRUPTED` 130 for Ctrl-C (128 + SIGINT); a second request keeps the first code.
- **Ctrl-C.** `proc_init` installs the TTY's interrupt handler, which calls `proc_kill(pid, PROC_EXIT_INTERRUPTED)` on the TTY's foreground pid (see [terminal](terminal.md)). Programs can't catch it (no signals yet).
- **Standard streams.** The C library is newlib, which keeps `stdin`/`stdout`/`stderr` per task. At spawn the kernel opens three `funopen()` streams on the process's TTY (stdout line-buffered, stderr unbuffered, stdio locks off since one task uses them) and the task makes them its own. Programs use `printf`/`fgets` as usual. Reading stdin first flushes the process's own stdout, so a prompt without a newline shows before the wait (newlib does that only for line-buffered input, and then for every process's streams). The streams sit on the process's own fds 0/1/2, so `write(1, ...)` reaches its TTY too; see [files](files.md).
- **What a process owns.** Its memory and its open files, freed and closed when it ends, whichever way (returning, `proc_exit`, `kill`, Ctrl-C, force-stop). `symbols.txt` maps the program's `malloc`/`calloc`/`realloc`/`free`/`strdup` and `malloc_fast` to `proc_mem.c`, which keeps the blocks in the record's `mem_list_t` (see [memory](memory.md)); `open`, `fopen` and the rest of the file calls to `proc_files.c` and `proc_stream.c`: a per-process fd table of up to `PROC_FILES_MAX` (16) fds, with its stdio streams listed in the record (see [files](files.md)). The table lock guards both, so a force-stop never finds a list half updated. At the end `proc_take_leftovers` frees the memory and takes the streams and fds out under the lock; they are closed after it (closing can wait on the SD card), and the debug console logs what was left (`2 leak left 3 blocks (106503 bytes) and 1 open files`). Program streams have stdio locks off (one task uses them), so closing them after a force-stop can't hang on a lock its task held. `free`/`realloc` of a pointer the process does not own ends it with `PROC_EXIT_ABORTED` (134, like `abort()`). Other C functions whose newlib version would act on the whole chip or on shared state are the kernel's, in `proc_libc.c`: `abort` ends the process (134; ESP-IDF's halts the chip), `setlocale` offers only `"C"` (newlib's locale is global), and `signal`, `system`, `tmpfile`, `tmpnam` fail (ENOSYS / NULL). `freopen` is the kernel's too (`proc_stream.c`).
- `ps` (`proc_info_t.mem_psram`, `mem_fast`) shows each process's memory: PSRAM is its malloc blocks plus its loaded image (`loader_image_size`), RAM its `malloc_fast` blocks. Zombies keep their image until waited for.
- Each process has a current directory, copied from its parent at spawn; relative paths in its calls start there ([files](files.md)). `opendir` stays out of `symbols.txt` until open directories are tracked per process (task 2.6).
- **Kernel logs** go to the debug console whatever task they run in (`esp_log_set_vprintf` in `proc_init`): otherwise ESP\_LOG inside a process would print to its TTY.
- `proc_table.c` holds the bookkeeping (slots, pids, argv copies, zombies, orphans, memory use per row), plain C with host tests; `proc.c` adds tasks, the lock, waiting and killing; `proc_mem.c`, `proc_files.c`, `proc_fd.c` and `proc_stream.c` (private header `proc_own.h`) what a process owns; `proc_libc.c` the other C library overrides.
- Programs (`hello`, `count`, `upper`) live in `src/rom/<name>/` and are files in `/rom`; kshell runs them from its current directory (see [kshell](kshell.md)).

## Open questions

- [ ] Threads: a second task in a process, and what proc_kill does to all of them.
- [x] Per-process file descriptors and current directory ([files](files.md)).
- [x] Per-process memory: tracked blocks, freed when the process ends.
- [x] Ctrl-C to stop the foreground program.
- [ ] Background programs reading the TTY (job control); catching Ctrl-C (signals).
