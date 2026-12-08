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
- Before changing code: check `.claude/DEV.lock` (master rules). `TEST.lock` doesn't block development, but it
  does block the board: while `TEST.lock` exists, TEST is using the board, so don't flash it or
  run board tests (host `make test` is fine); if the board is needed, wait or ask me. Take
  `DEV.lock` with the task and start time.
- When all development is finished and pushed: delete `DEV.lock`. Create
  `.claude/TEST.lock` (task, time, commit hash) only if I ask for a full TEST run; otherwise leave no
  `TEST.lock` behind (delete any you find that DEVELOP left, once your own board tests are done).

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
