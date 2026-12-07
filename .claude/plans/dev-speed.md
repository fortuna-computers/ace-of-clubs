# Plan: task 16.1, faster development tasks

A DEVELOP session follows this plan alone; ask Andre before departing from
it. This task changes one board test and several `.claude/` workflow files.
Andre approved those doc edits for this task (2026-12-07), so the usual rule
"DEVELOP doesn't edit other `.claude/` docs" does not apply to the files
named here.

## Goal

Cut the wall-clock time of a DEVELOP task. Measured 2026-12-07 from the
subagent transcripts of tasks 8.3 to 9.1.2:

- A task agent spends 30-45 min (Opus) or 8-28 min (Sonnet), with about half
  of the tool time in `make board-test`: 5-11 runs of about 1.3 min each,
  used as the edit-run-fix loop.
- Peak context grew from ~120k to ~280k tokens, because each cold agent
  re-reads large parts of the code (`programs/wm/` is ~6,100 lines). Every
  turn then re-processes all of it.
- Plans grew (170-400 lines) and changes grew (2,400-4,900 lines per commit),
  so auto-selection picks Opus.
- `boot.t` lists every file in `/sys/tests`, so any task that adds a test
  program breaks it. DEVELOP doesn't run `boot.t`, so TEST catches it. Task
  9.0.3 needed two TEST round-trips (10:20 to 14:04) for two one-line
  fixes.

## Decisions (Andre, 2026-12-07)

1. All five fixes below are one task.
2. The UART garbling (STATUS "Seen, not fixed") is a hardware question and
   Andre's call. It is not part of this task.

## Steps

1. **`test/board/boot.t`: stop listing `/sys/tests` whole.** Replace the
   `ls /sys/tests | sort` block with the pattern the file already uses for
   `/sys`:
   - a count range: `ls /sys/tests | grep -c .` expecting `~ [1-9][0-9]`
     (about 30 files today);
   - named files that boot itself relies on: `ls /sys/tests/hello
     /sys/tests/hello.txt`.
   Each other test program is exercised by its own `.t` or `test_*.py`
   file, so a missing one still fails there.
2. **`.claude/skills/run-tasks/SKILL.md`: the agents' test loop.** Rewrite
   step 4 of the agent prompt:
   - Iterate with host `make test` and `kernel/tools/kshell-drive.sh` (quick
     commands over the debug USB port), not with `make board-test`.
   - Run the touched board test files once when the change is done; again
     only after a fix for a failure they found. Aim for at most 2-3
     `board-test` runs per task.
   - Never the full battery (unchanged).
   Also add to step 1: "If the module file has a **Code map**, read it first
   and open only the source files the plan needs."
3. **`.claude/agreements/PLAN.md`: plan size.** Under "Plans", add: a plan
   longer than about 200 lines, or one expected to change more than about
   1,500 lines of code, is split into several tasks (e.g. 9.2.1a, 9.2.1b),
   each buildable and testable alone. Smaller tasks keep agent context low
   and let auto-selection pick Sonnet more often.
4. **Code map for the window manager.** In `.claude/modules/apps/gui.md`,
   add a `## Code map` section: one line per file in `programs/wm/` and
   `sdk/wm/` saying what it holds (read each file's top comment and its
   public functions; don't guess). Keep it to one line per file.
   Add to `.claude/agreements/DOCUMENTATION.md`: when a task adds or splits
   source files in a module that has a Code map, update the map.
5. **`.claude/plans/` check:** the open plans (`ui-core.md`, `wm-windows.md`
   and any others then present) are not rewritten by this task. List in the
   commit's `Open questions:` which of them exceed the new size rule, so a
   PLAN session can split them.

## Tests

- `BOARD_TEST_ARGS="boot" make board-test` passes.
- Host `make test` passes (nothing in it should change).
- Check by reading: the run-tasks prompt still has all six steps and keeps
  "Never the full battery"; `gui.md`'s Code map covers every `.c`/`.h` file
  in `programs/wm/` and `sdk/wm/` (`ls` both and compare).

## Open

- Whether the 2-3 runs cap in step 2 is right: check the `board-test` count
  in the next few task transcripts.
- Code maps for other large modules (kernel `proc`, `fs`, `net`) if their
  tasks show the same context growth.
