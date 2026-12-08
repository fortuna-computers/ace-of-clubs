# DEVELOP track

Changing code, programs, tests and build files. Never parallel. Read
`.claude/WORKING_AGREEMENT.md` (master) first.

## Input
- Only a pre-planned task (a plan file in `.claude/plans/`) or a clear instruction of what
  to do. If neither exists, stop and tell me to plan it in a PLAN session.

## How it runs
- The work is done by subagents, one per item, through the `run-tasks` skill
  (`/run-tasks 8.10 "fix the ping timeout"@haiku`). The main session coordinates and reports;
  it does not develop itself.
- Unless I name a model, Claude chooses the best agent for each item (the skill's auto ladder).
- **Design changes need my OK.** If the work reveals something the plan doesn't settle or a
  change of design (interfaces, structure, anything large), the agent stops and reports the
  question; the main session relays it to me. Never decide it on my behalf.

## Reporting
- Subagents report their state to the main session periodically (what they just finished,
  what they're doing, blockers), not only at the end. State this in every subagent prompt.
- The main session relays these updates to me in short messages, so I'm never left waiting
  in silence.

## Locks
- Development: check `.claude/DEV.lock` (master rules); if it exists, stop. Take it with the
  task and start time, and delete it when all development is finished and pushed.
- Board: while writing code, don't hold `TEST.lock`. Take `.claude/TEST.lock` (task, time) only
  for the moments the board is in use: flashing, `kshell-drive.sh`, `make board-test`. Delete it
  right after, in every outcome (also on a failure or timeout). If it exists, TEST (or another
  session) is using the board: keep working on code and host tests, wait, or ask me; never
  delete it without my OK. Host `make test` needs no lock.

## Tests
- Run a minimal set only: host `make test` and the board tests the change touches
  (`BOARD_TEST_ARGS="poll ipc" make board-test`). The full battery is the TEST track's job.
- Never commit broken code: the tests that were run must pass.

## Commit
- Commit and push to master. The message body has `Decisions:` and `Open questions:` sections
  listing what was settled or left open (the conversation is gone after `/clear`).
- Delete the task's plan file in the same commit and update its annotation in
  `.claude/TASKS.md`. Don't edit other `.claude/` docs; a DOCUMENTATION session does.
- Exception to "don't edit other `.claude/` docs": add your task's files to the module's Code map (the module file named in the plan). The DOCUMENTATION session still owns the prose of the module file.

## Failing tests first
- Read `.claude/FAILURE.md` at start. Failures listed there come before new work, unless I say otherwise.
