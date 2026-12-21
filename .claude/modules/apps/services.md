# Service manager (task 3.14; Settings page 9.13)

init starts and supervises **services**: long-running programs such as `telnetd`, defined in `system.conf`. A client library (`sdk/service/`) talks to init over a message queue; the `service` command and the Settings app's Services page use it. Behavior (definitions, states, the command, the log files) is in `doc/` once built: `doc/user/apps/shell/service.md`, `doc/user/apps/shell/init.md`, `doc/user/configuration.md`, `doc/developer/service-h.md`, `doc/internals/services.md`.

## Code map

- `sdk/service/service.h`: the client library's interface (`service_info`, `service_list/status/start/stop/restart`, `service_state_name`).
- `sdk/service/service_proto.[ch]`: plain C, host-tested (`sdk/service/test/test_service_proto.c`): the wire format, request and reply format/parse, errno names; compiled into both the library and init.
- `sdk/service/service_client.c`: one request per call: creates `/svc.<pid>`, sends to `/init`, waits up to 5 s (`mq_timedreceive`), unlinks.
- `programs/init/init.c`: `main`, the 100 ms loop (endings to sh/wm or the services, `svc_boot` once after sh and wm, `svc_tick`, `ctl_poll`), the sh and wm jobs.
- `programs/init/init_service.[ch]`: plain C, host-tested (`programs/init/test/test_init_service.c`, fake clock/spawn/config): the table of services, reading `[services]` and `init.services` (`svc_load`), the rules (`after_end`), the request handlers. Process work through `svc_spawn`, `svc_terminate`, `svc_now` (link-time seams).
- `programs/init/init_child.c`: those three on the board: argv split, stdin pipe, the log file and its rotation, process group, `chdir("/")` around the spawn; SIGTERM + `waitpid`.
- `programs/init/init_ctl.[ch]`: the queue `/init`: drain requests, call init_service, reply (dropped with a log line if the client's queue is gone).
- Built-in definition: `programs/etc/system.conf` (`[services] telnetd`, empty `init.services`).
- `programs/sh/service/service.c`: the `service` command (list, status, start, stop, restart); `programs/tests/svctest/svctest.c`: the test service (`run`, `crash`, `done`, `slow`); `test/board/service.t`: the board test (services named `bt-*`).

## Decisions

- **2026-12-13, Service manager (3.14) and Services page (9.13).** (Andre.)
  - **Definitions in `system.conf`:** `[services] NAME = /path arg arg` (split on spaces, no quotes), built-in ones in `/sys/etc/system.conf`, the user's added in `/sd/etc/system.conf`; at most 8 services. init reads the section again on each request, so a service added with `config set` works without a reboot. **Boot list:** `init.services = a b` (space-separated), started after sh and wm; an unknown name is logged and skipped. Why: no new file format or parser; `config` and `ace_config_set` already edit it.
  - **Control over a message queue, behind a library:** init owns the queue `/init` and checks it in its 100 ms loop. `sdk/service/` (`service.h`, `service_client.c`, and `service_proto.[ch]` shared with init) is compiled into programs like `sdk/wm/`, not kernel ABI (so not `<ace/...>`); no Lua binding yet. Wire format (private to the library, documented in internals): the client creates `/svc.<pid>` and sends text `<reply-queue> <verb> [name]`; the reply is `ok ...` or `err <ERRNO-NAME>`, `list` gives one line per service. Why: the WM's proven pattern; the command and the app share one implementation and the wire stays replaceable.
  - **Restart policy** (as wm's today): a service that ends without being asked, with a nonzero code, is restarted: at once if it ran 2 s or more; after a 5 s pause if it ended within 2 s, and after 2 quick endings in a row it is **failed** (not retried). Exit 0 = finished on purpose: **stopped**, not restarted. States: `stopped`, `running`, `waiting` (in the pause), `failed`. Status: name, command, state, pid, start time, restarts, last exit code, boot flag.
  - **Verbs:** `list`, `status`, `start`, `stop`, `restart`. `stop` sends SIGTERM (exit 143) and init replies only after the process has ended (the kernel force-stops after 2 s), so `stop; start` works; the client times out after 5 s. Start of a running service: `EALREADY`; stop of a stopped one: ok; start of a failed one clears it and starts; unknown name: `ENOENT`; no `/init` queue: `ECONNREFUSED`.
  - **Child setup:** a new process group (terminal Ctrl-C doesn't reach it), cwd `/`, init's environment; stdin is the read end of an empty pipe with no writer (EOF at once), because the kernel can't close a child's fd 0 (`kernel/proc/proc_spawn.c:78`).
  - **Log:** stdout and stderr go to `/sd/var/log/NAME.log` (append; init creates the folders); at each start a log over 64 KB is renamed `NAME.log.1` (replacing it). No SD card: the serial terminal. Why: telnetd's lines would otherwise land in the sh session; readable with `tail`.
  - **Command:** `service` (list) and `service status|start|stop|restart NAME`; errors on stderr, exit 1.
  - **9.13 is a Settings page,** not a program (as Processes, 9.4g): sixth page "Services", after Processes. A list (name, state, pid, boot mark) refreshed every 2 s while shown; Start / Stop / Restart act at once; a "Start at boot" check box edits `init.services` through Apply / Revert / Restore defaults. No log viewer yet.
  - **telnetd** (8.6a, planned) becomes the first built-in service, `[services] telnetd = /sys/telnetd`, added by whichever of 3.14 and 8.6a is built second.
  - Split: 3.14a library + init (`plans/service-init.md`), 3.14b command, test service, board test, docs (`plans/service-cmd.md`), 9.13 the page (`plans/settings-services.md`).
