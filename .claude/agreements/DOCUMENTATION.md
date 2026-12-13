# DOCUMENTATION track (Sonnet)

Moving things around and adding snippets to documents. Any number of sessions in parallel.
Read `.claude/WORKING_AGREEMENT.md` (master) first.

## Rules
- Same limits as PLAN (`agreements/PLAN.md`): documents only, never code, programs, tests or
  build files; commit and push at any point; no tests, no lock.
- No design work and no interviews: if the edit needs a decision, say so and ask, or hand it
  to a PLAN session.
- `doc/` (the human documentation) is changed only when I ask.

## Typical work
- Move text between documents, add a snippet to the right file, fix cross-references, tidy
  `.claude/` after a development session (the `/wrapup` skill: STATUS handoff, DECISIONS,
  OPEN_QUESTIONS, COVERAGE, moving implemented tasks from Part 1 to Part 2 of TASKS.md).
- Commit these as `Docs: ...`.
- When a task adds or splits source files in a module that has a **Code map** (a section in
  its `.claude/modules/` file), update the map.
