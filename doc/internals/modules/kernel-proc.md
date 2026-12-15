# proc.h

Processes: the kernel's process table on top of FreeRTOS tasks.

A process is a program run: a pid, a name, a parent, its arguments, a TTY
and one or more threads, each a FreeRTOS task. Its stdin, stdout and
stderr are its own, shared by its threads, and read and write its TTY, so
programs are plain C: main(argc, argv), printf, fgets. Any thread calling
exit(), main returning, a CPU fault or a kill ends every thread.

A process owns the memory it allocates and the files it opens: the
kernel frees and closes whatever is left when it ends (proc_mem.c,
proc_files.c, proc_stream.c; programs reach them through
sdk/symbols.txt). Its files are a table of file descriptors (fds) on
open files (file.h): fds 0, 1 and 2 are its TTY or what its parent chose
(a pipe, a file), and stdin, stdout, stderr and fopen() streams sit on
fds. It has a current directory, which
relative paths start from; a new process starts in its parent's.

An ended process stays in the table as a zombie, holding its exit code,
until its parent collects it with proc_wait(). Processes whose parent is
the kernel (pid 0), including orphans whose parent ended first, are freed
as soon as they end.

Errors are returned as negative errno values (-EAGAIN, -ESRCH...).

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`proc_init`](#proc_init)
- [`proc_spawn`](#proc_spawn)
- [`proc_spawn_file`](#proc_spawn_file)
- [`proc_wait`](#proc_wait)
- [`proc_waitpid`](#proc_waitpid)
- [`proc_kill`](#proc_kill)
- [`proc_kill_group`](#proc_kill_group)
- [`proc_exit`](#proc_exit)
- [`proc_self`](#proc_self)
- [`proc_system_shutdown`](#proc_system_shutdown)
- [`proc_list`](#proc_list)
- [`proc_chdir`](#proc_chdir)
- [`proc_getcwd`](#proc_getcwd)

## Types and constants

```c fragment
typedef struct tty tty_t;   // drivers/tty.h
```

```c fragment
#define PROC_MAX      16   // processes in the table, zombies included
#define PROC_STACK_MAX (1024 * 1024)   // bytes; the most a program may declare
#define PROC_NAME_MAX 15   // longer names are cut
#define PROC_THREADS_MAX   8    // threads in one process, main's included
#define PROC_THREADS_TOTAL 64   // threads in all processes together
```

Exit codes of a stopped process, like a shell's 128 + signal number.

```c fragment
#define PROC_EXIT_HANGUP      129   // its pty's master side closed (SIGHUP)
#define PROC_EXIT_INTERRUPTED 130   // Ctrl-C (SIGINT)
#define PROC_EXIT_ILLEGAL     132   // CPU fault: illegal instruction (SIGILL)
#define PROC_EXIT_ABORTED     134   // freed memory it did not own (SIGABRT)
#define PROC_EXIT_BUS         135   // CPU fault: unaligned or wrong-bus access (SIGBUS)
#define PROC_EXIT_ARITHMETIC  136   // CPU fault: integer divide by zero (SIGFPE)
#define PROC_EXIT_KILLED      137   // kill (SIGKILL)
#define PROC_EXIT_SEGFAULT    139   // CPU fault: bad address (SIGSEGV)
#define PROC_EXIT_PIPE        141   // wrote to a pipe no one reads (SIGPIPE)
```

```c fragment
#define PROC_FILES_MAX 16   // fds a process may have open, 0/1/2 included
```

The pgid argument of proc_spawn: which process group the new process
joins. A group is the processes Ctrl-C stops together (a shell's
pipeline), named after the pid of the one that started it.

```c fragment
#define PROC_PGID_INHERIT (-1)   // the caller's (the kernel's children: a new one)
#define PROC_PGID_NEW       0    // a new group, named after the new pid
                                 // (> 0: an existing group, zombies included)
```

A program's entry point: standard C main().

```c fragment
typedef int (*proc_main_t)(int argc, char **argv);
```

```c fragment
typedef enum {
    PROC_RUNNING,
    PROC_EXITED,   // zombie: ended by itself, waiting for proc_wait()
    PROC_KILLED,   // zombie: ended by proc_kill() (kill, Ctrl-C)
} proc_state_t;
```

One row of `ps`.

```c fragment
typedef struct {
    int pid;
    int parent;                    // 0: the kernel
    int pgid;                      // its process group (Ctrl-C stops a whole group)
    char name[PROC_NAME_MAX + 1];
    proc_state_t state;
    int exit_code;                 // valid once the process has ended
    size_t mem_psram;              // bytes in PSRAM: its malloc blocks and loaded code
    size_t mem_fast;               // bytes in internal RAM: its ace_malloc_fast blocks
    int threads;                   // its running threads, main's included (0 once ended)
} proc_info_t;
```

## proc_init

### Synopsis

```c fragment
void proc_init(void);
```

### Description

Set up the process table and make Ctrl-C on a TTY stop its foreground
process group (tty_set_foreground). Call once at boot, after tty_init and
before any other proc_ call.

## proc_spawn

### Synopsis

```c fragment
int proc_spawn(const char *name, proc_main_t entry, int argc, char *const argv[],
               tty_t *tty, const int stdio[3], int pgid);
```

### Description

Start a process running entry(argc, argv). argv is copied (argv[argc] is
NULL for the program). The caller becomes the parent.

Its fds 0, 1 and 2 (stdin, stdout, stderr): with stdio NULL, all three
are on tty; otherwise they are the caller's fds stdio[0], stdio[1] and
stdio[2] (shared, as on Unix after dup2), and tty may be NULL. The new
process gets no other fds. This is how a shell joins `a | b`: a's
stdio[1] is a pipe's write end, b's stdio[0] its read end.

It starts in the caller's current directory with a copy of the caller's
environment, in process group pgid (PROC_PGID_*).

Returns the new pid (> 0), -EAGAIN when the table is full, -EINVAL on
bad arguments, -EBADF when a stdio fd is not open in the caller (or the
caller is a kernel task, which has no fds), -EPERM when no process
(zombies included) is in group pgid, -ENOMEM when memory runs out.

## proc_spawn_file

### Synopsis

```c fragment
int proc_spawn_file(const char *path, int argc, char *const argv[], tty_t *tty,
                    const int stdio[3], int pgid);
```

### Description

Start the program in the ELF file at path (absolute), like proc_spawn().
The process is named after the file ("/sys/hello" runs as "hello"); its
loaded code and data are freed when the process is freed. Its stack is the
size the program declares (loader_stack_size), at least the 8 KB every
process gets and at most PROC_STACK_MAX. Returns the pid, or proc_spawn()'s
errors, or the loader's (loader.h): -ENOENT, -ENOEXEC (also for a stack
over PROC_STACK_MAX), -ENOSYS... -EACCES when path is a folder or a
file that is not executable (no execute bit: fs_file_mode in fs.h).

## proc_wait

### Synopsis

```c fragment
int proc_wait(int pid, int *exit_code);
```

### Description

Block until the child pid ends, store its exit code (if exit_code is not
NULL) and free it. Returns 0, or -ECHILD when pid is not a child of the
caller.

## proc_waitpid

### Synopsis

```c fragment
int proc_waitpid(int pid, int *exit_code, bool nohang);
```

### Description

Like proc_wait, for the child pid or, with pid -1, any child. With
nohang it does not block: it returns 0 when no such child has ended yet.
Returns the pid it freed, 0, or -ECHILD (no such child). A process
waiting here can be stopped (proc_kill), like one waiting for input.

## proc_kill

### Synopsis

```c fragment
int proc_kill(int pid, int exit_code);
```

### Description

Stop a process and free what it holds; it ends with exit_code
(PROC_EXIT_KILLED, PROC_EXIT_INTERRUPTED). It stops at its next terminal
or pipe read or write; one that does neither is stopped by force after a short
wait, so this may block for that long. If it was already asked to stop,
the first exit code stays. Returns 0, -ESRCH when there is no such
running process, -EINVAL for the caller itself (use proc_exit) or
pid <= 0.

## proc_kill_group

### Synopsis

```c fragment
int proc_kill_group(int pgid, int exit_code);
```

### Description

proc_kill() every running process in group pgid; this is what Ctrl-C
does to the terminal's foreground group. Returns 0, or -ESRCH when none
is running (the caller itself is skipped).

## proc_exit

### Synopsis

```c fragment
void proc_exit(int code) __attribute__((noreturn));
```

### Description

End the calling process with the given exit code. Returning from main()
does the same.

## proc_self

### Synopsis

```c fragment
int proc_self(void);
```

### Description

The caller's pid; 0 when the caller is a kernel task, not a process.

## proc_system_shutdown

### Synopsis

```c fragment
int proc_system_shutdown(bool reboot);
```

### Description

Shut the system down cleanly (proc_shutdown.c): end every process (the
caller last, init included, with PROC_EXIT_KILLED; no new one starts),
unmount /sd, turn Wi-Fi off without saving wifi.enabled, put the card in
terminal mode, then restart the chip (reboot) or say "You can turn off
the power now." on the terminal and idle (halt). The steps run in a
kernel task; a calling process waits there until it is ended. Doesn't
return, except -EBUSY when a shutdown is already under way (-ENOMEM: no
memory for the task; nothing was done).

## proc_list

### Synopsis

```c fragment
size_t proc_list(proc_info_t *out, size_t max);
```

### Description

Copy up to max rows into out, by pid. Returns how many were copied.

## proc_chdir

### Synopsis

```c fragment
int proc_chdir(const char *path);
```

### Description

Change the calling process's current directory to path (absolute, or
relative to the current one). Returns 0, -ENOENT, -ENOTDIR,
-ENAMETOOLONG (longer than PATH_SIZE - 1 once resolved, see path.h), or
-ESRCH when the caller is a kernel task, not a process.

## proc_getcwd

### Synopsis

```c fragment
int proc_getcwd(char *buf, size_t size);
```

### Description

Copy the calling process's current directory into buf. Returns 0,
-ERANGE when it does not fit in size bytes, -ESRCH for a kernel task.
