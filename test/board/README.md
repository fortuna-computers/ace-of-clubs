# Board tests

A test battery that runs on the PC and drives the board through its real
terminal: `sh` on UART0, through the DevKit's CH340 "UART" port. It checks
what has been built so far end to end: sh, the sbase tools, the file
systems, the kernel test programs (unpacked to `/sd/tests`, see below), Lua, vi, kshell and the
terminal itself. It takes tens of minutes (the summary shows where the time goes); run it after kernel or userland
changes, not on every build.

    cd kernel; make board-test                # everything
    make board-test BOARD_TEST_ARGS="sh vi"   # some files
    ../test/board/run.py --cmd 'ls /sd'       # reset, run one command, print it
    ../test/board/run.py -v --no-reset lua    # every test; skip the resets

What each file checks, and what is left out: `.claude/COVERAGE.md`.

Needs Python 3 with pyserial, the board on the bench, an SD card in it
(the tests work in `/sd/tmp/bt`, emptied first) and nothing else holding the
UART port. The graphics card is optional: without it the `% needs card`
tests are skipped. Files marked `destructive` run only with `--destructive`.

## The test programs

They are not on the ROM disk as plain files: `programs/tests/` is built into one
archive, `/sys/tests.tgz`. After the first boot the runner compares it with
`/sd/tests.tgz`; when they differ (a new firmware) it deletes `/sd/tests`,
unpacks the archive to `/sd/tests` and copies the archive over, printing
`unpacking /sys/tests.tgz to /sd/tests`. If that fails (no SD card) the run
stops. So `/sd/tests` belongs to the runner and is replaced whenever the
firmware changes. The samples users run (`uidemo`, `catch`, `html/`,
`tone.wav`) are plain files in `/sys/demos`.

## Running it by hand

Before you start:
- The board is on the bench, with both USB cables (UART and USB) plugged in
  and an SD card inserted.
- Nothing else has the UART port open (close `make serial` / picocom).
  `make monitor` on the USB port can stay open, but then the runner can't
  read panics.
- Python 3 with pyserial (`python3 -c "import serial"`). No ESP-IDF needed.
- Flash the firmware you want to test first (`make flash` in `kernel/`).
- Don't type on the board's keyboard while it runs: those keys reach sh too.

Commands, from `kernel/`:

| Command | What it does |
|---|---|
| `make board-test` | everything except the destructive tests (~3 min) |
| `make board-test BOARD_TEST_ARGS="sh vi"` | only `sh.t` and `test_vi.py` (names without `.t` / `test_`) |
| `make board-test BOARD_TEST_ARGS="-v lua"` | list every test, passed ones too |
| `make board-test BOARD_TEST_ARGS="--destructive destructive"` | only the destructive tests |
| `make board-test BOARD_TEST_ARGS="--destructive"` | everything |

Or call the runner directly (from the repo root):

    test/board/run.py                    # same as make board-test
    test/board/run.py fs programs        # some files
    test/board/run.py --no-reset sbase   # never reset between files (after a crash it still does)
    test/board/run.py --reset-each fs    # reset before every file (the old behavior)
    test/board/run.py --cmd 'ls /sd'     # reset, run one sh command, print it and its status
    test/board/run.py --probe            # time program starts (see "Timing"), then exit

Reading the result:
- Each file name is printed, then one line per failure, with what was expected
  and what came back (`-v` also prints `ok` lines), then the file's time,
  `  (34 s)`. A failure is tagged `[timeout]` (a wait ran out), `[mismatch]`
  (the output differed) or `[crash]` (the board rebooted).
- If the board crashed, the failure shows the panic lines from the debug log,
  and the runner resets the board and goes on.
- Before the last line: `boots: N, S s booting` (resets done and the time they
  took), `slowest:` (the five slowest files) and, if anything failed,
  `failures: 12 timeout, 3 mismatch, 1 crash`.
- The last line is the summary: passed, failed, skipped, seconds, and whether
  the graphics card answered (`graphics card: lost after ftpwin.t`: a card file
  failed and the card no longer answered, even after a reset; the files that
  need the card after it are skipped, one `skip` line each). Exit status: 0 if
  nothing failed (the failures before the loss count).
- After `slowest:` comes the `time:` block (see "Timing").
- `warning:` lines report odd things seen outside the tests (e.g. a boot that
  asked for the date).
- The raw traffic of both ports is in `test/board/out/uart.log` and
  `debug.log`, overwritten by each run.

The tests work in `/sd/tmp/bt`, which is emptied at the start of each file
and left there afterwards (for inspection).

**Test mode.** The runner turns the kernel's test mode on before the run
(kshell `testmode on`, typed on the debug USB port by the runner itself, then a reset) and off at the end. The proof is the UART's boot line `Test mode is on: ...` (the debug log loses bytes, so it is never read); up to 3 tries, each printing `run.py: test mode on (try N)`. While it
is on, settings live in RAM (`init.session = sh`, no services) and the card's
`/sd/etc/system.conf` is neither read nor written, so a run does not depend on
the card's settings and does not change them. The board reboots after the last
test, so it does not stay in test mode. The runner turns it off also on SIGTERM and
SIGHUP (a timeout, Ctrl-C of `make`); a SIGKILL, or a debug USB port that is gone, leaves the
board in test mode (the flag is kept in NVS): the runner then ends with `TEST MODE IS STILL ON`,
and `make board-test-off` (in `kernel/`) turns it off and reboots. A board in test mode says so
at every boot (`Test mode is on: ...`). Still written on the card outside `/sd/tmp/bt`: the
saved volume and speaker (`/sd/var/volume`, `speaker`, `audio.t`), service
logs (`/sd/var/log/bt-*`, removed after), `pixed.t`'s `/sd/px.fvb`.

## Soak (internal RAM drift)

`test/board/soak.py` is not part of the battery. It loops shell scenarios (`spawn`, `files`,
`fetch`, `sockets`, `net`, `threads`, `images`; loopback only) and reads `memwatch` before,
after round 1 (the baseline) and after the last round. A scenario passes if the internal
`free` and `largest` did not shrink by more than `--tol` bytes from the baseline.

    test/board/soak.py --calibrate          # idle board: print the noise, to choose --tol
    test/board/soak.py --tol 512 spawn fetch
    test/board/soak.py --list

On an idle board `free` moves by about 50 bytes; the default tolerance is 2048. Take
`.claude/TEST.lock` first. The GUI scenarios (open and close window programs) are not there:
they need a shell command to start a window program and close its window.

## Looking at a live board

`kernel/tools/attach.sh [-k] [-l LOG] [COMMAND[@SECONDS]...]` runs commands on a board that is
already running and prints the answers, without resetting it: it types into sh over the debug
USB port (`kshell-drive.sh` does the work). Opening that port leaves the board running (checked
2026-12-21: no boot banner, uptime and pids keep growing). With no commands it runs `ps` and
`memwatch`. With `-k` it enters kshell, runs the commands there (default `ps`, `heap`; also
`tasks`) and types `exit`, so the computer is not left frozen. Use it to inspect a live fault
such as the out-of-memory state of 16.52 before anything reboots the board. Do not use the UART
for this (pyserial's open resets the board through the DevKit's auto-reset circuit), and
`make monitor` may reset it too (idf.py's monitor toggles DTR/RTS on open by default).

## How it works

- **Ports.** Opening the CH340 resets the board, so that's the first boot.
  Between files the runner pulses the CH340's RTS (EN) with DTR off (GPIO0
  high: a normal boot) and checks the ROM's `boot:` line. The debug USB port
  is only read, never written, so a panic's backtrace ends up in the report.
- **A file starts from a clean board, not always a fresh boot (16.65b).** Right
  after each boot the runner records a baseline (`memwatch`: internal free RAM and
  process count; `config`: the settings). After each file it compares: more
  processes, internal RAM down by more than 16 KB, or other settings make the file
  *dirty*, with a `warning:` line saying what was left behind. The runner resets
  before the next file when the previous one was dirty, had a failure or crashed,
  when the file has `% reboot`, or with `--reset-each`. Otherwise it goes on from
  the same boot. After a crash it resets and goes on with the next test in the
  same directory.
- **Commands.** Each `$` line is typed as
  `echo _BT""S_; COMMAND; echo _BT""E_$?`. The output is what lies between the
  two markers (the quotes keep the echoed line from matching), with escape
  sequences and `\r` removed, and the number after the end marker is the exit
  status.
- **Typing.** The link garbles a received byte now and then: bits flip
  (mostly 0 to 1) on bytes that arrive a few milliseconds after the line went
  idle, and in long streams once the bridge starts to stutter; with Wi-Fi on
  it is many times worse (measured 2026-12-07: with typing one byte per ms,
  0 of 100 lines garbled with Wi-Fi off, 20 to 60 of 100 with it on; the
  Wi-Fi transmit power and the UART's clock source made no difference). So
  the runner types in 32-byte chunks with an 8 ms idle gap after each, and
  every sh line is checked: it is typed without Enter, sh's echo is compared
  with it, and on a mismatch the line is cleared (`ESC [ 0 m`, Ctrl-U) and
  typed again (5 tries); Enter must echo a new line too. The summary counts
  the lines typed again. Lines longer than sh's 510 bytes aren't checked.
  Keys sent with `b.send()` (vi, the Lua REPL) are not checked.
  `test_terminal.py`'s `test_long_burst_input` still sends one gap-free burst.
- **Logs.** Both ports, raw, in `test/board/out/` (`uart.log`, `debug.log`, `timing.tsv`).
- **Timing (16.66a).** Every command typed through `b.run` or `b.run_raw` is timed in
  three phases: *type* (typing the line, retypes included, up to Enter's echo), *run*
  (Enter's echo to the end marker; for a raw line, to the prompt) and *prompt* (end
  marker to the prompt). `out/timing.tsv` has one line per command (times in ms): file,
  `.t` line (`-` in `test_*.py`), phase (`test`; `health` after a file or a boot;
  `setup` for sync and file setup), type, run, prompt, retypes, command. It is written
  also when the run stops on Ctrl-C or a crash. The `time:` block of the summary
  gives: the totals (typing, running, prompt, time inside `test_*.py` outside `b.run`,
  boots, health checks, setup, and the rest of the wall time), the 10 slowest commands,
  the run time by program (first word; `bt.lua X`, `lua -e` and `lua` told apart; top
  15 by total) and the fixed `sleep N` in the commands typed.
- **`--probe`.** After the sync, times 20 runs each of `pwd` (raw and with markers),
  `true`, `echo x`, `lua -e ''`, `bt.lua wait-file`, `git` (its usage text) and a small
  `cat`, prints the median and maximum of the run phase, then estimates the cost of the
  two marker `echo`s per command and of starting one small ELF. No files run.

## Transcript files (`*.t`)

```
# comment
% timeout 30          seconds per command from here on (default 10)
% needs card          the whole file needs the graphics card
% destructive         the whole file runs only with --destructive
% reboot              reset the board before this file, even when it is clean

$ echo hello | tr a-z A-Z
HELLO
$ grep x nosuch; echo $?
grep: fopen nosuch: No such file or directory
2
$ false
? 1                   expected exit status (default 0; `? *` any)
$ ls -l f
~ -rwxrwxrwx .* f     ~ REGEX: the whole line matches
$ fdtest
...                   any number of lines
~ fdtest: \d+ passed, 0 failed
$! echo a | | b       typed as it is (no markers), for lines sh refuses;
~ sh: .*              output up to the next prompt, status from $?
```

Expected lines run until the next `$`, `#` or `%` line; blank lines at the
end are ignored. A lone `\` stands for an empty output line, and a leading
`\` makes the rest of the line literal. Each line is one sh line (at most 8
pipelines; sh has no `&&`, `||`, `if`, `for`, `2>` or globbing yet).

## Waiting (`bt.lua`)

A test does not sleep a fixed time for a window, a server or a file: it waits for
it with `lua /sd/tests/bt.lua [-t SECONDS] COMMAND ARGS...` (source
`programs/tests/bt.lua`, packed into `tests.tgz`). It polls every 100 ms
(default timeout 10 s). Exit 0 on success, 1 on a timeout (the line says what
it waited for: `bt: timed out after 10 s waiting for window "Notepad"`), 2 on a
usage error. State files (`NAME.pid`, `.out`, `.err`) go in the current folder.

| Command | Does |
|---|---|
| `wm-start`, `wm-stop` | start `/sys/wm/wm` (log in `wm.log`) and wait for `/mq/wm`; kill it and wait for `/mq/wm` to go |
| `spawn NAME PROG [ARGS...]` | start PROG in the background (stdout `NAME.out`, stderr `NAME.err`) |
| `wait-window TITLE`, `wait-no-window TITLE` | until `wm list` has (has not) a window with that title; the first prints the listing |
| `wait-window-prefix TEXT`, `wait-no-window-prefix TEXT` | the same for a title that starts with TEXT and goes on |
| `wait-file PATH [TEXT]` | until the file exists (and holds TEXT) |
| `wait-exit NAME`, `stop NAME` | until the process ended; kill it first |
| `wait-port PORT` | until a TCP connect to 127.0.0.1:PORT works (never for a one-shot `nc -l`) |

A fixed `sleep` stays only where time is under test (a timer, a timeout, a
rate) or nothing says "ready" (`nc -l`); it gets a `#` comment saying why.
`bt.t` tests the helper.

## Interactive tests (`test_*.py`)

Each `test_*` function gets the `Board` (see `run.py`) and runs in file
order. It types keys with `b.send()`, waits with
`b.wait_for(regex, timeout, start=offset)` and runs commands with `b.run()`.
It fails by raising `AssertionError` or `run.TestFailure`, and is skipped by
raising `run.Skip`. A module-level `DIRECTIVES = ["destructive"]` works like
`%` lines.

## Files

| File | What it checks |
|---|---|
| `boot.t` | environment init gives sh, mounts, the ROM disk |
| `sh.t` | quoting, variables, `$?`, pipes, redirections, `sh -c` and positional parameters, built-ins, PATH lookup, aliases, `&`, the line limit, syntax errors |
| `sbase.t` | every sbase tool |
| `tar.t` | tar, with `-z` through gzip |
| `fs.t` | `/sd` and `/sys` rules, paths, big files, renames, names (spaces, UTF-8, long), deep trees, many files |
| `programs.t` | `fdtest`, `pipetest`, `acetest`, `dltest`; exit codes 141/134; stdin; long pipelines; background jobs |
| `pty.t` | `ptytest`: `openpty`, master and slave sides, echo, Ctrl-C/Ctrl-D, window size, hang-up, flow control, limits, sh on a pty; the UART terminal afterwards |
| `crash.t` | CPU faults end only the faulting program, with the right exit code and sh's message; what it owned is freed |
| `threads.t` | `threadtest` (pthreads, C11 threads); a process with threads ending by exit, `thrd_exit`, a fault, a force-stop and `kill` |
| `config.t` | settings: test mode's start values, the `config` command, Lua `ace.config_*` |
| `sock.t` | `socktest`: sockets on loopback (TCP, UDP, IPv6, raw ICMP, non-blocking, poll, kills, limits, resolver), `fcntl`, `dup`, `dup2` |
| `tls.t` | `tlstest`: `<ace/tls.h>` errno cases and failed handshakes on loopback; `fetch https://` errors, `--cacert`, usage |
| `test_tls.py` | TLS against a Python `ssl` server on this PC over Wi-Fi (skipped without it): verified, unknown CA, `-k`, another host, expired, TLS 1.2, `fetch -v`, a 256 KB body, the 8-session limit, and the Lua `ssl` module (`luasec.lua`); test CA in `tls/` |
| `luasec.t` | Lua `ssl`: the module layout and `/sd/tests/luasec.lua` on loopback (no Wi-Fi); real handshakes are in `test_tls.py` |
| `lua.t` | the language, standard libraries, files, `os.execute`, scripts, `require` and C modules |
| `gpu.t` | window size from the card, `acetest gpu` (needs the card) |
| `game.t` | `gametest`: the game library against the real WM: window, draw calls, images, the 60 fps loop (needs the card) |
| `gamelua.t` | `gamelua.lua`: `require "game"` on the board, a Lua game in a window (conf/load/update/draw, image, quad), full screen and back (needs the card) |
| `test_terminal.py` | sh's line editor keys, history, Tab completion, Ctrl-C/D/L, canonical mode, `ISIG` off, `.shrc`, job notices, `ls` colors, `tail -f`, size reports in the input |
| `test_vi.py` | vi: insert, save, quit, `:q` refusing, delete, yank/put, `:s`, search, undo, `.`, Ctrl-C as Esc, `:!` refused, UTF-8 |
| `test_cpm.py` | `cpm`: the `A0>` prompt, `DIR`, `EXIT`, MBASIC, the drives (A:-D: read-only ROM, E: and F: on the SD card, the old B: moved to E:), the command search and the programs finding their files on their drive (WS, SC2, DBASE, TURBO, Hi-Tech C, ZORK), Ctrl-C is CP/M's and Ctrl-] leaves |
| `test_kshell.py` | entering and leaving kshell, its commands, programs from kshell, `ps` and `kill`, the hidden TTY waiting, the alternate screen |
| `test_destructive.py` | `acetest eject`, setting the clock (put back from the PC), `mv` to `/sd2` (only if `/sd2/BOARD-TEST-SCRATCH` exists) |
