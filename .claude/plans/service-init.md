# Plan 3.14a: service manager, the client library and init's part

## Goal
init supervises the services defined in `[services]`, starts `init.services` at boot and
answers requests on the queue `/init`; `sdk/service/` is the client library. Host tests for the
protocol and the supervision rules. No command yet (3.14b): test on the board with a throwaway
call from Lua or `mq`, or wait for 3.14b's board test.

## Decisions
`modules/apps/services.md`, DECISIONS "Service manager (3.14) and Services page (9.13)". What the
code needs beyond it:

```c
// sdk/service/service.h
#define SERVICE_NAME_MAX  15
#define SERVICE_CMD_MAX   127
#define SERVICE_MAX       8
typedef enum { SERVICE_STOPPED, SERVICE_RUNNING, SERVICE_WAITING, SERVICE_FAILED } service_state;
typedef struct {
    char name[SERVICE_NAME_MAX + 1];
    char command[SERVICE_CMD_MAX + 1];
    service_state state;
    int pid;            // 0 when not running
    time_t started;     // last start (0: never)
    int restarts;       // automatic restarts since boot
    int last_exit;      // -1: never ended
    bool boot;          // in init.services
} service_info;
// All return 0, or -1 with errno: ECONNREFUSED (no /init queue), ETIMEDOUT (no reply in 5 s),
// ENOENT (no such service), EALREADY (start of a running one), EINVAL (bad name), or what
// init's spawn failed with (start).
int service_list(service_info *out, int max);          // returns the count (<= max)
int service_status(const char *name, service_info *out);
int service_start(const char *name);
int service_stop(const char *name);
int service_restart(const char *name);                 // stop (if running), then start
const char *service_state_name(service_state s);       // "stopped", "running", ...
```

- `service_proto.[ch]` (plain C, used by both sides): format and parse a request
  (`<reply-queue> <verb> [name]`) and a reply (`ok`, `ok <service line>`, `err <ERRNO-NAME>`);
  a service line is space-separated fields with the command last (it holds spaces). Errno
  names to and from numbers: a small table of the codes above.
- `list` replies with several messages: one per service, then `ok end` (fits the 1 KB default
  message; 8 services).
- init's queue: `mq_open("/init", O_CREAT|O_EXCL|O_RDONLY|O_NONBLOCK)`, as the WM's `/wm`
  (`programs/wm/wm.c:517`). The reply queue is opened `O_WRONLY|O_NONBLOCK` and closed after
  replying; a client that went away is skipped (logged once).
- Names: `[A-Za-z0-9_-]`, 1-15 characters (config key rules); a longer `[services]` key or
  command is logged and skipped.

## Steps
1. **Module file:** add the Code map to `.claude/modules/apps/services.md` (this commit) and a
   row for it to `.claude/design.md`'s module index (after Settings app).
2. **`sdk/service/`:** `service.h`, `service_proto.[ch]`, `service_client.c` (create
   `/svc.<pid>`, send, wait for the reply(ies) with `mq_timedreceive` or `poll` up to 5 s,
   unlink and close). `sdk/ace-program.cmake`: `ACE_SERVICE` next to `ACE_WM_CLIENT`
   (line 61); `kernel/main/rom.cmake`: `program_sources_init ${ACE_SERVICE}` and the header in
   the DEPENDS list (line ~106). If SDK users get it as `ACE_SERVICE` opt-in like the others,
   say so in its doc page.
3. **init, split it** (it is 126 lines and will roughly triple): keep `init.c` (main loop, sh
   and wm jobs) and add `init_service.[ch]` (the service table, reading `[services]` and
   `init.services`, start/stop/tick, the log file, the child setup) and `init_ctl.c` (the
   `/init` queue: read a request, call init_service, reply). Supervision decisions (quick
   ending, waiting, failed, exit 0 = stopped) go in a pure function over a struct and the
   clock, so they are host-testable; reuse the same rule for the wm job if it falls out
   naturally (don't force it).
   - Loop: `waitpid(-1, WNOHANG)` result goes first to sh/wm, then to the services; then the
     queue is drained (non-blocking); then the 100 ms sleep. A service's ending must be matched
     by pid, and its exit code kept (`WEXITSTATUS`; a kill shows as 128+sig).
   - `stop`: `kill(pid, SIGTERM)`, then `waitpid(pid, &st, 0)` (blocks at most ~2 s), mark
     stopped, reply. sh/wm endings in that window are caught by the next loop's `waitpid(-1)`.
   - Start: re-read `[services]` (`ace_config_entry` loop, or `ace_config_get` per name;
     look at `sdk/include/ace/config.h:44`); keep the state of services already known by name.
     A running service whose definition disappeared keeps running and is listed.
   - Child: `posix_spawnattr_setpgroup(&a, 0)` + `POSIX_SPAWN_SETPGROUP`; file actions:
     a fresh `pipe()`'s read end → 0 (close init's copies of both ends after spawn), the log fd
     → 1 and 2. cwd: init `chdir("/")` before the spawn and back to its own after (init has no
     per-child cwd; sh/wm already use `chdir($HOME)` before their start, DECISIONS "Sessions
     start in `$HOME` (3.13)" in `modules/kernel/processes.md`).
   - Log: `mkdir /sd/var`, `/sd/var/log` (ignore EEXIST); if `NAME.log` is over 64 KB,
     `rename` to `NAME.log.1` (remove the old `.1` first if rename doesn't replace); open
     `O_WRONLY|O_CREAT|O_APPEND`. Failure (no card): log one line on init's stderr, give the
     child init's own 1 and 2.
   - Boot: after sh and wm are started, start every name in `init.services`.
   - Log lines on init's stderr for each start, ending (code), giving up, and bad definition:
     `init: service telnetd ended (exit 1); starting it again in 5 s`.
4. **Built-in definitions:** in `programs/etc/system.conf`, an empty `[services]` section with
   a comment showing the format, and `services =` (empty) under `[init]` with a comment. If
   telnetd (8.6a) / httpd (8.6b2) are already built, add `telnetd = /sys/sh/telnetd` /
   `httpd = /sys/sh/httpd` (not in `init.services`).
5. **Host tests** (`sdk/service/test/test_service_proto.c`, `programs/init/test/test_init_service.c`,
   both in `make test`, next to `test_wm_proto` in `kernel/Makefile:259`):
   - proto: round trip of every verb; a command with spaces; a name too long / with a `.` or a
     space (EINVAL); unknown verb; unknown errno name maps to EIO; a truncated reply.
   - supervision (fake clock): ends after 10 s with code 1 → restarted at once, restarts 1;
     ends within 2 s → waiting 5 s, then started; two quick endings in a row → failed, no
     start after; exit 0 → stopped, no restart; stop asked → stopped whatever the code (143);
     start of failed → running, quick counter reset; start of running → EALREADY; stop of
     stopped → 0.
   - config parsing: `[services]` with 9 entries (the 9th skipped and logged), a bad name, an
     empty command; `init.services` with an unknown name and with extra spaces.
6. **Docs (DEVELOP writes):** `doc/user/apps/shell/init.md` (services, the boot list, logs);
   `doc/user/configuration.md` (`[services]`, `init.services` rows); a new
   `doc/developer/ace/service.md` (or wherever `doc/developer/README.md` puts SDK libraries) (the library: functions, errors, linking), linked from
   `doc/README.md`; a new `doc/internals/services.md` (the queue, the wire format, the
   supervision rules, the log rotation), linked from `doc/README.md` and from
   `doc/internals/ipc.md`.
7. Run `make test` and the board battery's `boot.t`, `sh.t`, `wm.t`, `config.t` (init changed).
   On the board, a smoke check is enough (the verbs are tested with the command in 3.14b):
   boot reaches sh and wm, and `ls /mq` shows `init`.
8. TASKS.md: mark 3.14a done in its row; delete this plan in the same commit.

## Tests
Host tests above (step 5). The board test of the verbs comes with the command (3.14b).

## Open
- Whether `restart` should reset `restarts` (provisional: a start or restart by hand resets
  the quick counter, not `restarts`).
- A service still in `waiting` when `stop` comes: becomes stopped, no kill (nothing running).
