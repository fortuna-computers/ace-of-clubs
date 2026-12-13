# ace/proc.h

Processes and the clean shutdown. To stop a process use the standard `kill()` ([signal.h](../posix/signal.md)). Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

## Functions

- [`ace_proc_list`](#ace_proc_list)
- [`ace_reboot`](#ace_reboot)
- [`ace_halt`](#ace_halt)

## ace_proc_list

### Synopsis

```c fragment
#define ACE_PROC_NAME_MAX 15
#define ACE_PROC_RUNNING 0
#define ACE_PROC_EXITED  1   // ended by itself; its parent has not waited yet
#define ACE_PROC_KILLED  2   // ended by kill() or Ctrl-C; not waited for yet

typedef struct {
    int pid;
    int parent;                       // 0: the kernel
    int pgid;                         // its process group
    char name[ACE_PROC_NAME_MAX + 1]; // longer names are cut
    int state;
    int exit_code;                    // once it has ended
    size_t mem_psram;                 // bytes in PSRAM: malloc blocks and code
    size_t mem_fast;                  // bytes in internal RAM
    int threads;                      // running threads (0 once ended)
} ace_proc_info_t;

int ace_proc_list(ace_proc_info_t *out, int max);
```

Lua: `ace.ps()`

### Description

Fills `out` with up to `max` processes, as `ps` shows them, ended ones not yet waited for included. At most 16 exist at once.

### Return value

How many. In Lua: a list of `{ pid, parent, pgid, name, state, exit_code, mem_psram, mem_fast, threads }`, with `state` `"running"`, `"exited"` or `"killed"`.

## ace_reboot

### Synopsis

```c fragment
int ace_reboot(void);
```

Lua: `ace.reboot()`

### Description

Shuts the system down cleanly and restarts it: every process ends (the caller last, with exit code 137), `/sd` is unmounted, Wi-Fi goes off (`wifi.enabled` stays as it was) and the screen goes back to the terminal.

### Return value

Nothing on success. -1 with `EBUSY` (a shutdown is already under way) or `ENOMEM` (nothing was done).

## ace_halt

### Synopsis

```c fragment
int ace_halt(void);
```

Lua: `ace.halt()`

### Description

As `ace_reboot`, but leaves the system in a safe state: it shows "You can turn off the power now." and idles until RESET or a power cycle (no deep sleep).

### Return value

As `ace_reboot`.
