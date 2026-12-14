# Plan 3.14b: the `service` command, a test service and the board test

## Goal
`/sys/service` lists services and starts, stops, restarts and shows one, through
`sdk/service/` (3.14a). A test program `/sys/tests/svctest` and a board test `service.t`
check the whole chain: config → init → queue → command, the log file and the restart policy.
Needs 3.14a (`plans/service-init.md`).

## Decisions
`modules/apps/services.md`, DECISIONS "Service manager (3.14) and Services page (9.13)". What the
code needs beyond it:

- Usage: `service` (list), `service status NAME`, `service start NAME`, `service stop NAME`,
  `service restart NAME`. Anything else: usage on stderr, exit 2. A failing call:
  `service: start telnetd: No such service` style (`strerror`, but ENOENT says "no such
  service" and ECONNREFUSED "init is not answering"), exit 1.
- List output, one line per service, a header first, columns fixed width:
  `NAME            STATE     PID BOOT COMMAND` / `telnetd         running    12 yes  /sys/telnetd`.
  No services: just the header.
- Status output, `key: value` lines: name, command, state, pid, started (local time
  `%Y-%m-%d %H:%M:%S`, or `never`), restarts, last exit (`none` when -1), boot (`yes`/`no`),
  log (`/sd/var/log/NAME.log`).
- `svctest MODE`: `run` prints `svctest: tick N` every second for ever (flushes); `crash`
  prints one line and exits 1 at once; `done` prints one line and exits 0; `slow` runs 3 s,
  then exits 1 (a non-quick ending, restarted at once).

## Steps
1. `programs/service/service.c` (one file), `program_sources_service ${ACE_SERVICE}` in
   `kernel/main/rom.cmake`. Code map row in `modules/apps/services.md`.
2. `programs/tests/svctest/svctest.c`.
3. `test/board/service.t` (look at `config.t` for the save/restore of `/sd/etc/system.conf`
   and its `[bt]` pattern; use services named `bt-*` and drop them at the end, also when a
   stopped run left them):
   - `config set services.bt-run "/sys/tests/svctest run"`, `service start bt-run`,
     `service status bt-run` shows `running` and a pid; `ps` shows `svctest`.
   - `sleep 2; tail -n 1 /sd/var/log/bt-run.log` shows a tick.
   - `service start bt-run` again: exit 1, "already running".
   - `service stop bt-run`: `status` shows `stopped`, last exit 143; `ps` no longer shows it.
   - `service restart bt-run` from stopped: running; then stop.
   - `bt-crash` (`crash`): start; it ends at once, waits 5 s, starts again, ends at once
     again (2 quick endings) → after `sleep 7` status is `failed`, restarts 1, last exit 1.
     `service start bt-crash` clears it (status not `failed` right after the reply).
   - `bt-done` (`done`): start, `sleep 1`, status `stopped`, last exit 0, restarts 0.
   - `bt-slow` (`slow`): start, `sleep 4`, status `running`, restarts 1.
   - Errors: `service start bt-none` exit 1 "no such service"; `service frob` exit 2;
     `service status` with no name exit 2.
   - `service` list contains the `bt-run` line with its command.
   - Log rotation: write 70 KB into `/sd/var/log/bt-run.log` (`head -c` from a file, or Lua),
     `service start bt-run`, then `/sd/var/log/bt-run.log.1` exists and `bt-run.log` is small.
     Stop it.
   - Clean up: stop every `bt-*`, unset the keys, remove `/sd/var/log/bt-*`.
   - Boot start (`init.services`) needs a reboot: leave it to `test_destructive.py` only if a
     reboot test already exists there; otherwise list it in `COVERAGE.md` "Checks by hand".
4. Docs (DEVELOP writes): new `doc/user/apps/shell/service.md` (synopsis, the output formats,
   errors, examples), linked from `doc/README.md`'s shell programs line; `doc/user/apps/shell/init.md`
   points to it. `.claude/COVERAGE.md`: a `service.t` entry and the by-hand boot check.
5. If telnetd (8.6a) / httpd (8.6b2) are built and 3.14a didn't add them, add
   `telnetd = /sys/sh/telnetd` / `httpd = /sys/sh/httpd` under `[services]` in
   `programs/etc/system.conf` and a line about running it as a service in its doc page.
6. Run `make test` and the board battery (`BOARD_TEST_ARGS="service boot config"` first, then
   the full one per the `/dev` skill).
7. TASKS.md: 3.14 done (move to Part 2 with 3.14a); delete this plan in the same commit.

## Tests
`service.t` above; it is the board test of 3.14a's init part as well.

## Open
- Timing in `service.t` uses `sleep`; if the board's load makes it flaky, poll `status` in a
  `sh` loop instead of fixed sleeps.
