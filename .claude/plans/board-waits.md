# Plan: board tests wait for conditions, not fixed sleeps (16.65d, e1-e4)

## Goal

The `.t` files hold 367 lines with fixed sleeps (`sleep 1`, `P.sleep(3)`), about
737 s of a full run spent waiting whether or not the thing is ready, and still
failing when it is slower. Replace them with waits on the actual condition
through one test-only helper, `bt.lua`, then convert the files in batches.

## Needs

- 16.65d, e1, e2: the graphics card answering (the files are `% needs card`; with
  no card they skip, which proves nothing). Confirmed when a `/test` run's
  summary says `graphics card: yes` after FAILURE.md 2026-12-20 (which saw the
  card stop answering). e3 and e4 do not need the card.
- 16.65a done (its per-file times are how each step shows what it saved).

## Decisions

DECISIONS "Faster board tests (16.65)" holds the what and why. What the code
needs beyond it:

- File `programs/tests/bt.lua`; it lands in `/sd/tests/bt.lua` through
  `tests.tgz` like `ftpserv.lua` (DECISIONS "Test programs as an archive (16.59)";
  check that a plain `.lua` file in `programs/tests/` is packed as is).
- Called from sh lines as `lua /sd/tests/bt.lua [-t SECONDS] CMD ARGS...`
  (a script, not a `require` module: the transcripts call it from sh).
  Exit 0 on success, 1 on timeout or failure, 2 on a usage error. Messages go
  to **stdout** (sh has no `2>`, and the transcript must see them). Message form: `bt: timed out after 10 s waiting for
  window "Notepad"`.
- Polls every 100 ms (`posix.sleep(0.1)`); default timeout 10 s; `-t` changes it.
- State files in the current directory (the scratch `/sd/tmp/bt`): `NAME.pid`,
  `NAME.err` (the child's stderr), `NAME.out` (its stdout).
- Commands:

| Command | Does | Prints on success |
|---|---|---|
| `wm-start` | spawn `/sys/wm/wm`, stderr to `wm.log`, pid to `wm.pid`; wait until `/mq/wm` exists | nothing |
| `wm-stop` | kill the pid in `wm.pid` (15); wait until `/mq/wm` is gone | nothing |
| `spawn NAME PROG [ARGS...]` | spawn PROG (a path), stdout to `NAME.out`, stderr to `NAME.err`, pid to `NAME.pid`; does not wait for it (it runs on as an orphan, freed when it ends: `doc/internals/processes.md`) | nothing |
| `wait-window TITLE` | run `/sys/wm/wm list` (stdout through `posix.pipe`) until a line ends with `"TITLE"` | that last `wm list` output, whole (so the transcripts' expected `wm list` lines stay as they are) |
| `wait-no-window TITLE` | until no line ends with `"TITLE"` | nothing |
| `wait-file PATH [TEXT]` | until PATH exists (and contains TEXT, plain find) | nothing |
| `wait-exit NAME` | until the pid in `NAME.pid` is not in `ace.ps()` (`doc/developer/lua/lua-ace.md`) | nothing |
| `stop NAME` | kill the pid in `NAME.pid` (15), then `wait-exit NAME` | nothing |
| `wait-port PORT` | until a TCP connect to 127.0.0.1:PORT succeeds (luasocket), then close | nothing |

  `wait-port` connects, so it is only for servers that take many connections
  (`httpd`, `telnetd`, `ftpserv.lua`, `webserv.lua`), never for a one-shot
  `nc -l` (the probe would use up its only connection). For `nc -l ... & sleep 1`
  keep the sleep, with the comment `# nc -l has no ready signal`.
- A fixed sleep stays only where time itself is under test (a timer, a timeout,
  a rate) or nothing observable says "ready" (the `nc -l` case); each kept one
  gets a short `#` comment saying why.

## Conversion pattern

Today (`calc.t`, `notepad.t:27`):

```
$ lua -e 'P=require("posix") w=P.spawn({"/sys/wm/calc"}) P.sleep(2) P.wait(P.spawn({"/sys/wm/wm","list"})) P.kill(w,15) P.wait(w) P.sleep(1)'
...
~ window \d+: client \d+, .* "Calculator"
...
```

After:

```
$ lua /sd/tests/bt.lua spawn calc /sys/wm/calc
$ lua /sd/tests/bt.lua wait-window Calculator
...
~ window \d+: client \d+, .* "Calculator"
...
$ lua /sd/tests/bt.lua stop calc
$ lua /sd/tests/bt.lua wait-no-window Calculator
```

The WM start one-liner (`notepad.t:23`, 29 files) becomes `bt.lua wm-start`, its
stop (`notepad.t:48`) `bt.lua wm-stop`. Where a file then reads `wm.log` or
`*.err`, keep the names it used (`spawn` takes NAME so `gw.err` stays `gw.err`).

## Steps

### 16.65d The helper, `wm.t` and `notepad.t` (M)

1. Write `programs/tests/bt.lua` (table above). Usage text on a bad call.
2. A `bt.t` file for the helper itself (no card needed except where noted):
   `wait-file` on a file a background `sleep 1; echo x > f &`-style line makes
   (sh has `&`); `-t 1 wait-file nosuch` prints the timeout line, exit 1;
   `spawn`/`wait-exit`/`stop` on `/sys/sh/sleep 30`; usage error exit 2;
   `wait-port` against `httpd` or `ftpserv.lua` (no card). The window commands
   are covered by `wm.t`/`notepad.t` (`% needs card`).
3. Convert `notepad.t` and the WM start/stop in `wm.t` (wmtest starts its own WM
   in the middle part: leave that as it is).
4. `make` (the archive rebuilds), `make flash`, then
   `make board-test BOARD_TEST_ARGS="bt wm notepad"`. Compare each file's time with 16.65a's baseline
   (commit message).
5. Docs: `test/board/README.md` gets a short "Waiting" section (the helper, its
   commands, the rule for fixed sleeps); COVERAGE.md lists `bt.t`.

### 16.65e1 GUI files, first half (M)

`calc.t chip8.t files.t frotz.t games.t geminiwin.t gopherwin.t help.t
hexedit.t i2cgui.t ide.t imgview.t`. Convert, run them, compare times.

### 16.65e2 GUI files, second half (M)

`ftpwin.t game.t mail.t mdview.t news.t pixed.t rss.t scrsaver.t settings.t
synth_app.t term.t weather.t web.t wificonf.t wiki.t`. `ftpwin.t` keeps its
short-line rule and `h.lua` until 16.8c removes them.

### 16.65e3 Network clients (M)

`fetch.t ftp.t telnet.t telnetd.t` (the most sleeps: 29, 24, 5, 14 lines).

### 16.65e4 The rest (M)

Every other `.t` file still holding a sleep (`grep -l sleep test/board/*.t`):
today `net.t tls.t gopher.t service.t sbase.t ipc.t httpd.t poll.t sh.t
programs.t audio.t threads.t ssh.t sshd.t memwatch.t crash.t`. Many of these
sleeps are the thing under test (`sbase.t`'s `sleep`, `poll.t`): keep them with
the comment. The `test_*.py` files are out of scope (their `time.sleep` calls
are on the PC side).

Each e-step: convert, `make`, `make flash`, run the converted files (one
`board-test` with all of them); commit messages give the time saved per file.
No full battery (the TEST track's job): the `/test` run after e4 shows the total.

## Tests

- `bt.t` (step d2) for the helper.
- Each converted file must pass as before; a timeout must name what it waited for.
- After e4: `grep -n sleep test/board/*.t`, every kept sleep commented. The next
  `/test` run's time against 16.65a's baseline (expected: several minutes less).

## Open

- Whether a client's window can appear in `wm list` before the client has drawn
  it: if a test then checks pixels or screenshots too early, add `wait-file` on a
  file the test program writes, or keep a short sleep with a comment.
- 10 s default may be short for TLS handshakes over Wi-Fi; use `-t` there.
