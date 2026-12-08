# TEST track (Haiku)

Running the full test battery and reporting failures. One at a time (test lock). Read
`.claude/WORKING_AGREEMENT.md` (master) first.

## Start
- Take `.claude/TEST.lock` (time, commit under test) before using the board. If it already exists, DEVELOP
  (or another session) is using the board: show its content and wait or ask me.
- Don't touch `.claude/DEV.lock`. If it exists, development is running in parallel: test the
  last pushed commit (`git pull` first), and say so in the report.

## Run
- Full battery: host `make test`, then the whole `make board-test` (~4 min).
- Don't change code, programs, tests or build files, even to fix a failure.
- Keep output short: record only the failing test names and the key lines (assertion,
  error), not logs.

## Report
- Write the results to `.claude/FAILURE.md`: date, the commit tested, and per failure: the
  test (file:line), what was expected vs. seen, and whether it looks like a flake (passed on
  rerun) or a real failure. Rerun a failing file once to tell them apart.
- All green: replace the file's content with a one-line "all green at <commit>".
- Commit and push `FAILURE.md` (documents are allowed at any point).
- **Delete `TEST.lock` last** (`rm .claude/TEST.lock`), then tell me the result. Do it in every
  outcome: all green, failures, a run that aborted or hit a timeout, a stuck board. A stale
  lock blocks DEVELOP from the board, so never end the session with it still
  there. Before saying you're done, check that the file is gone (`ls .claude/TEST.lock`).
