# TEST track (Haiku)

Running the full test battery and reporting failures. One at a time (test lock). Read
`.claude/WORKING_AGREEMENT.md` (master) first.

## Start
- Run only when `.claude/TEST.lock` exists (DEVELOP created it). If it doesn't, ask me.
- Don't touch `.claude/DEV.lock`; if it exists, development is running: wait and tell me.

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
- Delete `TEST.lock` last, then tell me the result.
