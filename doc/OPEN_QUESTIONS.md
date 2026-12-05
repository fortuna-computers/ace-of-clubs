# Open questions

Provisional choices made in code or tests, waiting for a decision.

- **CR LF from the terminal.** CR and LF each end a line, so a terminal that sends CR LF produces an extra empty line (same as Linux). Alternative: ignore LF right after CR. Lives in `src/kernel/drivers/tty/tty_ldisc.c` (`canonical_input`), test `test_cr_and_lf_both_end_a_line`.
- **GPT cards are not read.** A GPT card shows as one non-FAT slot (type EE). (exFAT is planned: task 1.6.) Lives in `src/kernel/fs/fs_mbr.c`, test `test_non_fat_slots_are_skipped`.
- **Clock prompts and CR LF.** The date/time prompts read lines in the TTY's canonical mode, so a terminal sending CR LF gives an extra empty line, which cancels the time prompt (see "CR LF from the terminal"). Lives in `src/kernel/clock/clock.c` (`read_answer`).
- **`format` prompt reads its own answer.** It accepts `y`/`yes` (any case); a terminal sending CR LF leaves the LF for kshell, which shows one extra prompt. Lives in `kshell_files.c` (`ask_yes`).
- **`format` on very small cards.** FAT32 needs about 65525 clusters; smaller cards (under ~32 MB) get "too small for FAT32" instead of falling back to FAT16. Lives in `src/kernel/fs/fs.c` (`fs_format_sd`).
- **`write` CR LF handling.** `write` and the `format` prompt read lines with `read_line()`, which skips an LF right after a CR so a CR LF terminal doesn't end `write` early. kshell's own line editor still treats both as Enter. Lives in `src/kernel/kshell/kshell_files.c` (`read_line`).
- **Kill timing.** A killed process stops at its next terminal read/write; after 2 s it is deleted by force, which can leave a lock taken (e.g. FatFs mid-write). Force-stop checked on the board with Ctrl-C on a Lua busy loop. Lives in `src/kernel/proc/proc.c` (`proc_kill`, `force_stop`).
- **`close(fd)` under a stream.** The stream keeps working on its own reference to the file until `fclose` (Unix would fail its next I/O with EBADF). Lives in `src/kernel/proc/proc_stream.c`.
- **`fdopen` mode not checked** against how the fd was opened; the file itself refuses a read or write it does not allow (EBADF). Lives in `proc_stream.c` (`proc_fdopen`).
- **`freopen(NULL, mode, f)`** (change mode only) fails with EINVAL and closes `f`: streams don't keep their path. Lives in `proc_stream.c` (`proc_freopen`).
- **`getcwd(NULL, size)`** fails with EINVAL (glibc would allocate a buffer). Lives in `src/kernel/proc/proc_files.c`.
- **Kernel tasks calling a program's file call** (`open`, `fopen`...) get ESRCH and an error log. Lives in `proc_files.c` (`lock_process`).
- **4 open files per SD partition** (`MAX_OPEN_FILES` in `src/kernel/fs/fs.c`), so a program hits ENFILE long before its 16 fds. Raise it when a program needs more (each costs a FatFs file buffer).
- **Background readers.** A background program reading the TTY competes with kshell for typed input; no job control yet. Lives in `kshell_proc.c`.
- *(ABI review, task 4.1)* **First exported symbol list.** Picked by me: the newlib internals the headers need, plus common stdio, stdlib, string, ctype, math, time, `setjmp`/`longjmp` and locale functions, passed through to newlib except the kernel's own versions (`exit` → `proc_exit`, the `malloc` family, `fopen`/`fclose`/`freopen`, `abort`, `setlocale`, `signal`, `system`, `tmpfile`, `tmpnam`). Since the ABI only grows, every line is a commitment. Lives in `src/kernel/loader/symbols.txt`.
- *(ABI review, task 4.1)* **Program build flags.** `-std=gnu23 -Os`, `-Wall -Wextra -Werror`, libgcc linked into each program (double arithmetic, divisions) instead of exported by the kernel. Lives in `src/main/rom.cmake` (`program_cflags`, `program_ldflags`).
- *(ABI review, task 4.1)* **Program header `<ace.h>`.** The system's own calls for programs (`malloc_fast` for now) are declared in `src/programs/include/ace.h`, added to the program build with `-I`. Name and place are provisional. Lives in `src/main/rom.cmake` (`program_include`).
- *(ABI review, task 4.1)* **C library calls with nothing behind them.** `signal()` fails with ENOSYS (Ctrl-C still ends the program); `system(NULL)` is 0 and `system(cmd)` fails with ENOSYS; `tmpfile()` fails with ENOSYS and `tmpnam()` returns NULL (no `/tmp`); `setlocale()` accepts only `"C"`/`""`. Lives in `src/kernel/proc/proc_libc.c`.
- *(ABI review, task 4.1)* **`clock()` counts from boot**, not the process's CPU time (newlib's, through ESP-IDF's `_times_r`), so Lua's `os.clock()` works for timing differences only. Passed through in `src/kernel/loader/symbols.txt`.
- **Pipe buffer: 4 KB in PSRAM**, writes up to 512 bytes atomic (POSIX's minimum `PIPE_BUF`). Lives in `src/kernel/file/file_pipe.c` (`PIPE_SIZE`) and `pipe_buf.h` (`PIPE_BUF_ATOMIC`).
- **Environment memory is the kernel's.** A process's variables are allocated from the kernel heap and freed with its slot, so `ps` doesn't count them in its memory. Lives in `src/kernel/proc/proc_env.c`, `proc_table.c`.
- **`posix_spawnp` with no PATH** searches `/rom`; an empty PATH entry is the current directory (POSIX). Lives in `src/kernel/proc/proc_spawn.c`.
- **`waitpid` by group** (pid 0 or < -1) fails with EINVAL; options other than `WNOHANG` too. Every end reports as an exit (`WIFEXITED`), with the 128 + signal code. Lives in `proc.c` (`proc_waitpid`), `proc_spawn.c`.
- **`tcsetpgrp(fd, 0)`** means "no foreground group" (not POSIX, which has no such value): it stands in for a shell ignoring SIGINT. `tcgetpgrp` returns 0 then. Lives in `proc_spawn.c`.
- **`access()` ignores the mode**: whatever exists is readable, writable and runnable (no permissions yet; writing to `/rom` still fails with EROFS). `stat()` on `/` and mount points reports a directory with nothing else filled in. Lives in `proc_files.c`.
- **sh: unquoted empty expansions are dropped** (`hello $UNSET` gets no argument) but values are never split into more words (`$X` with spaces stays one argument). Lives in `src/rom/sh/sh_expand.c`.
- **sh: background job table of 8.** A 9th `&` job still runs, but its end isn't announced and `jobs` doesn't list it. A job's exit code is its last command's. Lives in `src/rom/sh/sh.c`.
- **sh: `NAME=value` with anything else on the line** (`X=1 hello`, piped, redirected, `&`) is an error, not a one-command variable. Lives in `sh.c` (`assign`).
- **sh: foreground "Killed" message** only for exit 137; other non-zero exits print nothing (as other shells do; `$?` has the code). Lives in `sh.c` (`run_pipeline`).
