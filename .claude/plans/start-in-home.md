# Plan: sessions start in `$HOME` (task 3.13)

## Goal
init changes to `$HOME` (`/sd/home`) before it starts sh or wm, so the shell, the window
manager and everything they start (term windows, Start-menu programs) begin in home, as
after a Unix login. Today everything starts in `/` (the kernel's children start at `/`;
children copy their parent's directory).

## Decisions
- Entry: `modules/kernel/processes.md`, Decisions, "Sessions start in `$HOME` (3.13)".
  It holds the reasons. What the code needs is below.
- Each time init starts or restarts a job (sh or wm), it first tries `chdir(HOME)`. If that
  works, the job starts in home. If it fails, init does `chdir("/")` and the job starts there.
- Logging: when the chdir fails, print one line on stderr (the UART):
  `init: home /sd/home: <strerror>; starting in /`. To keep restarts from repeating it,
  print it only when the result changes from the last try (a `static` flag; the first
  failure always prints). When home becomes reachable after a failure, print nothing.
- init doesn't create `/sd/home`. kshell isn't touched (its own directory, starting at `/`).
  The prompt (`\w`) isn't touched.

## Steps
1. `programs/init/init.c`: add a helper `static void enter_home(void)` that does the chdir
   with the fallback and logging described above. Call it at the top of `job_start`, before
   `start()`. Update the file's head comment (what init does) with one line about it.
2. `.claude/modules/kernel/processes.md`, the `init` bullet in the module's body: add
   "starts each job in `$HOME` (falls back to `/`)". The decision entry is already written.
3. `.claude/COVERAGE.md`: list the new board check (step 4), and add this to "Checks by hand":
   boot with no card, or with no `/sd/home`: the line from the Logging decision, and `pwd`
   prints `/`.
4. Board test: in `test/board/test_terminal.py` (or wherever a test already ends sh and waits
   for the next prompt; reuse its helper), add `test_new_shell_starts_in_home`:
   `mkdir -p /sd/home` (it may be missing on the battery card), `exit` sh, wait for
   init's new prompt (sh ended after more than 2 s, so no 5 s pause), `pwd` → `/sd/home`,
   then `cd /sd/tmp/bt` so later tests find their directory. Check that the runner's own
   start (it `cd`s to `/sd/tmp/bt`) still works. `boot.t`'s `pwd` runs after that `cd`, so it
   stays as it is; check the other `.t` files for any line that assumes `/` and fix them.
5. `doc/`: no page covers the starting directory today. If one does by the time this task is
   developed, update it.
6. Run `make` and `make board-test`. Then commit, delete this plan in the same commit, and move
   3.13 to Part 2 of `TASKS.md`.

## Tests
- Board: `test_new_shell_starts_in_home` (above). The rest of the battery must pass unchanged,
  apart from any fixes step 4 makes for lines that assumed `/`.
- By hand (no card or no `/sd/home`): the fallback and its one log line. init has no host
  tests and the helper is about 10 lines, so no host test harness is added for it.

## Open
- None.
