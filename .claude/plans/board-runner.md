# Plan: the board runner measures, resets only when dirty, cuts card cascades (16.65a-c)

## Goal

Make a full battery run faster and its report sharper, in the runner only
(`test/board/run.py`). The last full run (FAILURE.md, 2026-12-20) took 2488 s
with 86 boots, and one lost graphics card gave ~165 failures that each waited
out a timeout. Three subtasks, each one commit:

- **a** measure: where the time goes, and what kind each failure is;
- **b** reset before a file only when the board is dirty (or asked);
- **c** when the card is lost, say so once and skip the card files.

## Needs

- The board on the bench with the graphics card answering (16.65c runs `wm`,
  `notepad`, `calc`). Confirmed when a `/test` run's summary says `graphics
  card: yes` after FAILURE.md 2026-12-20 (which saw the card stop answering).
  16.65a and 16.65b do not need the card.

## Decisions

DECISIONS "Faster board tests (16.65)" holds the what and why. What the code
needs beyond it:

- Timeouts get their own exception: `class Timeout(TestFailure)`, raised by
  `wait_for` (`run.py:227`, today a plain `TestFailure("timeout (...)")`).
  Every `except TestFailure` keeps catching it. The kind of a failure: `timeout`
  if the exception is a `Timeout`, `crash` for `BoardCrash`, else `mismatch`.
- Health thresholds: `RAM_DROP = 16 * 1024` (internal `free` from `memwatch`).
  The baseline process count is taken from `memwatch`'s `procs=` right after
  the boot's sync (init, sh, memwatch itself).
- New directive `% reboot`: reset before this file even when the board is clean.
- New flag `--reset-each`: the old behavior (reset before every file).
  `--no-reset` keeps its meaning (never reset, except after a crash).

## Current code (read before changing)

- `run_file` (`run.py:619`): resets when `not args.no_reset or board.crashed`,
  then `board.setup()` (empties `/sd/tmp/bt`, detects the card once:
  `run.py:456-466`, `self.card` stays set for the whole run).
- `main` (`run.py:707`): the first file runs without a reset (the board just
  booted); summary at `run.py:781-790` (`board.retyped`, `board.warnings`,
  the card line).
- `requirements_unmet` (`run.py:612`): `% needs card` skips when `not board.card`.
- `recover` (`run.py:669`): after a failed test, Ctrl-C or a reset if crashed.
- Directives are parsed by `parse_transcript` (`.t`) and `DIRECTIVES` (`.py`).

## Steps

### 16.65a Measure (S)

1. `Timeout(TestFailure)` raised by `wait_for`.
2. `Results.fail(name, why)` records the kind (above); the FAIL line shows it:
   `  FAIL  wm.t:23 [timeout]`.
3. `Board.reset` counts boots and adds up the seconds from the RTS pulse to the
   synced prompt (`self.boots`, `self.boot_seconds`).
4. `run_file` always prints the file's time on its name line once done (today
   only with `-v`): print the name first as now (so a hang shows where), then
   `  (34 s)` after it; keep a list `(seconds, name)`.
5. Summary, before the final line: `boots: 86, 412 s booting`; `slowest: wm.t 210 s,
   ftp.t 190 s, ...` (5); `failures: 12 timeout, 3 mismatch, 1 crash`.
6. `test/board/README.md`: fix the run time ("about 3 minutes" is ~40 now; write
   "tens of minutes; the summary shows where the time goes"), describe the new
   summary lines and the `[kind]` tag. COVERAGE.md: nothing (no check changes).
7. Run `make board-test BOARD_TEST_ARGS="boot sh fs"` and paste the summary in the
   commit message. No full battery (the TEST track's job, `/dev` skill): the next
   `/test` run's summary is the baseline for b-c and 16.65d-e.

### 16.65b Reset when dirty (S)

1. `Board.health()` runs `memwatch` and `config` (one `run` each) and returns
   `(internal_free, procs, config_text)`; `ps` only when procs differ (for the
   message). Parse `memwatch`'s one line (`doc/user/apps/shell/memwatch.md`).
2. After each boot's `sync` (in `reset`, and after the first boot in `main`),
   `board.baseline = board.health()`.
3. After each file that ran (in `run_file`, at the end; skipped files touch
   nothing), `dirty = board.check_health(name)`:
   - procs > baseline: dirty, `warning: wm.t left processes: <ps lines but init, sh, ps>`;
   - baseline free - free > `RAM_DROP`: dirty, `warning: wm.t: internal RAM free dropped 21 KB`;
   - config text differs: dirty, `warning: config.t changed settings: <the differing lines>`.
   Drops under `RAM_DROP` are not reported (noise of first-use pools, see 16.52).
4. Before a file, reset if: `board.crashed`; or a test of the previous file failed;
   or the previous file was dirty; or the file has `% reboot`; or `--reset-each`.
   Never with `--no-reset` (unless crashed). A health check that itself fails
   (TestFailure) counts as dirty.
5. Add `% reboot` to `boot.t` and `config.t`.
6. Run `make board-test BOARD_TEST_ARGS="boot config sh fs programs crash"` (a
   crash, a clean file and the reboot files in one run): fewer boots than files,
   no new failures. No full battery here: a file that fails only after another
   one shows in the next `/test` run, and gets `% reboot` (with a comment saying
   what it needs fresh) through the "fix the failing tests" item.
7. Docs: README "How it works" (the reset policy replaces "Each file starts from a
   fresh boot"), the `%` directives list (`% reboot`), the flags (`--reset-each`);
   `.claude/COVERAGE.md` gets one line: the runner reports leaks and leftovers
   between files.

### 16.65c Cascade cut (S)

1. `Board.card_alive()`: runs `/sd/tests/winsize`, true if it answers a size other
   than 24x80 (same test as `setup`, `run.py:461-466`; move that code into it).
2. In `run_file`, after a file with `% needs card` had a failure: if
   `not card_alive()`: reset, check again; still not alive: `board.card_lost =
   name`, `board.card = False`.
3. `requirements_unmet`: with `board.card_lost`, skip reason `card lost after
   X.t`; print the skip once per file as now (one line each, no per-test lines).
4. Summary card line: `graphics card: lost after ftpwin.t` when it happened.
   Exit status still 1 (the failures before the loss stay counted).
5. Check: a normal run of `wm notepad calc` passes as before. The loss path is a
   hand check: Andre unplugs the card's power during `run.py wm notepad calc`; the
   report shows one failing file, then `card lost after X.t` skips. If Andre isn't
   at the bench, commit after the normal run and add the check to COVERAGE.md
   "Checks by hand".
6. Docs: README "Reading the result" (the lost-card line).

## Tests

- a: the summary lines appear and add up (sum of file times ~ total; boots = 1 + resets).
- b: the step-6 run has fewer boots than files and no new failures; `--reset-each`
  boots once per file; a file left dirty on purpose (by hand: `sleep 100 &` as a
  temporary test line, not committed) gives the warning and a reset before the next.
- c: by hand, as in step 5.

## Open

- `RAM_DROP` 16 KB is a guess; adjust from the warnings of the first runs
  (OPEN_QUESTIONS if it needs changing).
- Wi-Fi's connection state is not in the health check (only `config`); add `wifi`
  output if a file is seen leaving Wi-Fi connected and the next one failing.
