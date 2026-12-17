# 16.44: IDE leaks its reap timer (endless blank lines, later runs killed)

## Goal
After a run ends through the hang-up path, the IDE's repeating 100 ms reap timer keeps firing.
Fix it so the timer is always cancelled when the run ends. Decision: ide.md "IDE: reap timer leak (16.44)".

## The bug (seen on the board 2026-12-16)
- `begin_hangup()` (`programs/wm/ide/ide_run.c:217`) closes the pty master and starts a repeating
  `STOP_POLL_MS` (100 ms) timer, `reap_poll`. This path is used by Stop, and by `on_master`
  (`ide_run.c:269`) when the pty gives EOF/EIO before the child has exited (a timing race:
  "sometimes").
- `reap_poll`'s reaped branch (`ide_run.c:196-199`) sets `run.timer = -1` and then calls
  `finish()`. `finish()` (`ide_run.c:139`) cancels only `run.timer >= 0`, so the timer stays armed.
  The comment there is right that cancelling from inside is safe (`sdk/ui/ui_loop.c:208` copies
  the entry before the call), but the code never cancels.
- Every later tick: `run.child` is 0, `waitpid(0)` fails with EINVAL, the error branch calls
  `finish(0, false)`, which writes `"\r\n...\r\n"` to the output pane. The debug console shows
  `ide: waitpid 0: Invalid argument` every 100 ms.
- On the next Play, the orphan timer polls the new child: after 2 s it sends SIGHUP, after 4 s
  SIGKILL, and the run ends broken the same way. Only restarting the IDE clears it.
- No other GUI program has the same bug. Every other `timer = -1` set inside a callback is
  for a one-shot timer or follows `ui_timer_cancel(id)` (player.c, files_job.c, ide_def.c,
  page_datetime.c, lui_watch.c). This was checked while planning.

## Steps
1. `reap_poll`, reaped branch: drop `run.timer = -1` (and its comment). `finish()` cancels it.
2. Guard at the top of `reap_poll`: if `run.child == 0` (no run), cancel the timer by its `id`
   argument, log `ide: reap timer with no run: stopped` to stderr once, and return. An orphan
   timer then can't finish or kill anything.
3. Make sure `finish()` and `ide_run_stop_now()` still set `run.timer = -1` after cancelling (they
   already do: lines 147, 250).
4. COVERAGE.md "Checks by hand", add:
   - IDE Stop and hang-up (16.44): Play a program that loops forever (`while true do end`),
     Stop it, wait 5 s: no blank lines in the output pane and no `waitpid 0` on the debug
     console; Play again: it keeps running past 5 s; then a short program twice in a row.
   - The missing 5.4k item: in the IDE, Play a Teal project twice (the second starts without
     delay), edit one file (one `Wrote:` line), a runtime error links to the `.tl` line.
5. `TASKS.md`: move 16.44 to Part 2; delete this plan file.

## Tests
- `ide_run.c` has no host test, and `ide.t` can't press Play or Stop (it can't drive the
  menus), so the check is by hand (step 4). A host harness for `ide_run.c` is out of scope.
- `make test` and `test/board/ide.t` must still pass.
- If the board is free, DEVELOP may reproduce it before and after the fix: start a looping
  program in the IDE, press Stop, and watch the debug console (`kernel/tools/kshell-drive.sh -l LOG ""`)
  for `waitpid 0`.

## Docs
None in `doc/`: the documented behavior is unchanged.

## Open
Nothing.
