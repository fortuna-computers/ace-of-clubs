# Plan: board battery timing (16.66a)

## Goal

Find out where the full battery's 36 minutes go, per command, so the 10-minute target
(DECISIONS "Battery in 10 minutes (16.66)") can be planned from numbers. Test-side only:
`test/board/run.py` and its README. No change to the system, the `.t` files or the
`test_*.py` files.

## Facts (checked)

- Last full run (2026-12-20, at 032bb677): 2161 s, 88 files, 18 boots (52 s), 138 retyped
  lines. Slowest: git.t 164 s, scrsaver.t 137 s, test_cpm.py 95 s, weather.t 80 s,
  telnetd.t 80 s. The `.t` files hold 1959 commands; 568 start `lua`, 449 of them
  `lua /sd/tests/bt.lua`; their fixed sleeps add up to ~222 s, the `test_*.py` ones ~33 s.
  Median ~0.68 s per command excluding sleeps; `sh.t` (mostly builtins) ~0.2 s.
- Each command is typed as `echo _BT""S_; CMD; echo _BT""E_$?` (`run.py:42-43`, `run():445`).
  `echo` is **not** an sh builtin (`programs/sh/sh/sh.h:21` lists cd pwd exit shift unset
  set jobs kshell alias unalias; `echo` is an sbase ELF, `kernel/main/rom.cmake:325`): every
  command starts two extra programs.
- `Board.run` (`run.py:445-463`): `enter()` types the line and checks its echo (retyping a
  garbled one, `:380-405`), then waits for the start marker, the end marker, and the prompt.
  `run_raw` (`:465`) types a line without markers. `test_*.py` files call `b.run(...)`
  directly and also wait on their own (`wait_for`, `quiet`, `time.sleep`).
- Outside commands: `reset()` (`:270`, counted in `boots`), `health()` after each file
  (`:289`, two commands: `memwatch` and `config`), `sync_tests` at start (`:324`).
- Summary printing: `run_battery` (`:862-897`); per-file time in `run_file` (`:680-702`).
- `bt.lua`'s `wait_for` checks the condition before its first 0.1 s sleep
  (`programs/tests/bt.lua:46-56`), so `wait-file` on an existing file is a no-op wait.

## Steps

1. **Per-command record.** In `Board.run` and `Board.run_raw`, time three phases with
   `time.monotonic()`: *type* (from the start of `enter()` to Enter's echo, retypes
   included), *run* (Enter's echo to the end marker; for `run_raw`, to the prompt), *prompt*
   (end marker to the prompt). Append one record to a list on the board object: current
   file name, the `.t` line when known (pass it in from `run_case`; `test_*.py` calls get
   none), the command text, the three times, and the retype count. The current file name
   is set by `run_file`; calls outside a file (`sync_tests`, health, reset) are labeled
   `(runner)`.
2. **Timing file.** At the end of a run (also when it stops on Ctrl-C or a crash: write it
   in a `finally`), write `test/board/out/timing.tsv`: one line per record, tab-separated
   (`file line type run prompt retypes command`), times in ms. `out/` is already the logs'
   folder (check it is gitignored).
3. **Summary.** After the existing `boots:`/`slowest:` lines, print a `time:` block:
   - totals: typing, running, prompt, inside `test_*.py` but outside `b.run` (file time
     minus its records), boots, health checks, and the rest (whatever the sum of the above
     leaves of the wall time);
   - the 10 slowest commands (file:line, run time, command cut to 60 characters);
   - by program: the first word of each command (`lua /sd/tests/bt.lua X` counts as
     `bt.lua X`, `lua -e` as `lua -e`, other `lua FILE` as `lua`), with count, total run
     time and median, the top 15 by total;
   - the time named in fixed sleeps: the sum of `sleep N` in the commands typed, and its
     share of the run time.
   Keep it under ~35 lines; the full detail is the `.tsv`.
4. **Probe.** A new option `--probe`: after sync, run each of these 20 times through
   `board.run` and print count, median and max of the *run* phase, then exit (no files):
   - `pwd` (a builtin: the floor: two `echo`s plus the shell),
   - `true` (the smallest sbase ELF),
   - `echo x`,
   - `lua -e ''` (Lua's start),
   - `lua /sd/tests/bt.lua wait-file /sd/tests/bt.lua` (`bt.lua`'s start, no wait),
   - `git --version` (the largest ELF used in the battery; if `--version` is not there, the
     cheapest git command that prints and exits),
   - `cat /sd/tests/bt.lua > /dev/null` (a small file read, for scale).
   Also print, from `pwd`'s and `true`'s medians, the estimated cost of the two marker
   `echo`s per command and of starting one small ELF. Document `--probe` in
   `test/board/README.md`.
5. **Run.** On the board: `--probe` (record its output in the commit message), then
   `BOARD_TEST_ARGS="sh git scrsaver bt" make board-test` to see the new summary on files
   with very different profiles (note the `time:` block in the commit message). No full
   battery: the next `/test` run gives the full-battery numbers, and the planning round for
   16.66b+ starts from them.

## Tests

- Host: `run.py` has no host tests; check the summary code on a hand-made record list
  with a few lines run under `python3 -c` (not committed), including an empty list and a
  file with no records.
- Board: the files in step 5 pass as before (timing must not change any result); the
  `.tsv` has one line per command typed; `--probe` ends with status 0 and leaves test mode
  as the normal run does.

## Docs

`test/board/README.md`: the `time:` summary, `out/timing.tsv`, `--probe`. `.claude/COVERAGE.md`
needs nothing (no check added).

## Open

The next step (16.66b and on: an on-board runner that runs a whole `.t` file as one
script, `echo` as an sh builtin or a cheaper marker, `bt` in C, the screensaver timeout in
seconds for tests, faster ELF loading) is planned with Andre after the numbers.
