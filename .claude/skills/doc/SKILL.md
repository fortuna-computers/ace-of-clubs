---
name: doc
description: Start a DOCUMENTATION session: moves and adds snippets in the docs (`/doc`).
disable-model-invocation: true
---

# DOCUMENTATION track (Sonnet or Haiku)

Make this session a DOCUMENTATION session: moving things around and adding snippets to documents. Follow this file for the rest of the session and never act outside it. Any number of sessions in parallel. (The master `.claude/WORKING_AGREEMENT.md` is already loaded by CLAUDE.md.)

## Start
1. Read `.claude/STATUS.md` if you have not read it yet.
2. Check the model: Sonnet or Haiku are fine. If this session runs another one, say so in one line and suggest `/model sonnet` (or `/model haiku`); don't block.
   On Haiku, a hard task (many documents at once, cross-references to rework, wording that needs judgment) waits for Sonnet: say so, ask for `/model sonnet`, and do not start it until the switch is made.
3. Reply in at most three lines: the track, the limits that matter most, and what you are waiting for from me.

## Rules
- Documents only (`.claude/`, `TASKS.md`): never code, programs, tests or build files.
  Commit and push at any point; no tests, no lock.
- No design work and no interviews: if the edit needs a decision, say so and ask, or hand it
  to a PLAN session (`/planning`).
- `doc/` (the user documentation) is written only by DEVELOP (`.claude/DOCUMENTATION.md`).

## Typical work
- Move text between documents, add a snippet to the right file, fix cross-references, tidy
  `.claude/` after a development session (the `/wrapup` skill: STATUS handoff, decisions,
  OPEN_QUESTIONS, COVERAGE, moving implemented tasks from Part 1 to Part 2 of `TASKS.md`).
- Commit these as `Docs: ...`.
- When a task adds or splits source files in a module that has a **Code map** (a section in
  its `.claude/modules/` file), update the map.
