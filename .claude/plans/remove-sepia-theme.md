# Plan: remove the "sepia" text theme from the defaults (16.70)

## Goal
The built-in text themes are `light`, `dark` and `green`. `sepia` is gone from the system:
its file is not shipped in `/sys/etc/textthemes`, and the docs no longer list it.

## Decisions (from the interview, 2026-12-21)
- Remove it completely: stop shipping `sepia.conf`; nobody can pick it from the built-in set
  (Andre: "1"). Users who want it can write their own `/sd/etc/textthemes/sepia.conf`.
- No notice or new code for a saved choice of sepia: nobody chose it (Andre: "ignore it").
  The existing fallback (`sdk/ui/ui_theme.h:59`, `sdk/ui/ui_texttheme.c`: default, then the
  built-in `light`) stays as it is.
- The decision entry is in `.claude/modules/apps/ui.md` `## Decisions` ("Sepia removed from the
  built-in themes (16.70)"), written by the planning session. DEVELOP does not add it again.

## Steps (one commit, DEVELOP)
1. `git rm programs/etc/textthemes/sepia.conf`. The ROM build copies the whole directory
   (`kernel/main/rom.cmake`, `etc/textthemes`), so no build file changes.
2. `doc/user/text-themes.md`: the line "Four themes are built in: `light` (black on white),
   `dark` (white on black), `sepia` (dark red on yellow) and `green` (green on black)." becomes
   "Three themes are built in: `light` (black on white), `dark` (white on black) and `green`
   (green on black)."
3. `doc/developer/gui/ui-theme.md` line 34: built in `light`, `dark`, `green` (drop `sepia`).
4. `.claude/modules/apps/ui.md` line 193 (the built-in list in the Store paragraph): drop `sepia`.
5. `TASKS.md` row 16.70: the Effort column gets `S`. Planned column: `Plan: remove-sepia-theme.`
   (the annotation names the plan file). DEVELOP deletes this plan file in its commit.

## Tests
- No test names `sepia` (checked: `test/`, `sdk/ui/test/`). The host tests use `light` and
  `green` only, so nothing changes there.
- DEVELOP runs `make test` before its commit. The board battery is not needed: no program
  changes.
- Check: `grep -rn -i sepia programs/ doc/ .claude/modules sdk/` finds nothing except
  DECISIONS/TASKS_DONE history and this plan.

## Open
- Nothing.

## Not in this task
- No change to how themes are parsed, stored or fall back.
- No new built-in theme in place of sepia.
