# Plan: Frotz picker, index, Start menu and Files (14.28e)

## Goal

`frotz` with no story lists the shipped games; titles come from `zcode.txt`; the Start
menu's `[Emulators]` and Files open it. After 14.28d.

## Decisions

modules/apps/frotz.md "Frotz (14.28)". Exact choices:
- **Index** `zcode.txt` (provisional, OPEN_QUESTIONS "Frotz (14.28)"): in a story's
  folder, one line per story, `FILE TITLE...`; `#` comments and blank lines skipped; a
  bad line logged (`frotz: zcode.txt:LINE: ...`) and skipped. Pure parser
  `zcode_index.[ch]`, host-tested. `programs/zcode/zcode.txt` written from 14.28a's
  `SOURCES.md`.
- **Picker:** a `ui_list` in the window (before the screen widget exists), rows = titles
  (else file names) of `/sys/zcode/` files with `.z1`-`.z8`, `.zblorb`, `.zlb`, sorted by
  title; Enter or double-click starts the story in the same process (the screen widget
  replaces the list); Esc closes. `frotz DIR` lists that folder.
- Start menu: in `programs/etc/start.menu` `[Emulators]` (gui.md "Start menu
  `[Emulators]`"; create it right after `[Games]` if 14.26c/14.27d have not), entry
  `Frotz = /sys/wm/frotz`.
- Files: `sdk/util/open_util` gets `OPEN_FROTZ` → `/sys/wm/frotz` for `.z1`-`.z8`,
  `.zblorb`, `.zlb` (case-insensitive), before the hexedit/notepad fallback.

## Steps

1. `zcode_index.[ch]` + host test; `programs/zcode/zcode.txt`.
2. Picker in `frotz.c` (or `frotz_pick.c` past ~400 lines); window title "Frotz" while
   picking, "Frotz - <title>" in a game.
3. Start menu entry; `open_util` table + `sdk/util/test/test_open_util.c` (`.z5`,
   `.Z5`, `.zblorb` → OPEN_FROTZ).
4. `frotz.t`: `frotz` opens "Frotz"; a fixture folder with a bad index line logs the
   message.
5. Docs: `frotz.md` (picker, `zcode.txt`, `frotz DIR`), the Files page (what opens
   `.z5`), the Start menu text where it lists sections. Code map. COVERAGE "Checks by
   hand": every shipped story starts from the picker; the Start menu entry; double-click
   a `.z5` in Files.

## Tests

Host: index good line, title with spaces, comment/blank, too few fields (logged,
skipped), lookup by name; `open_util` extensions. Board: `frotz.t`.

## Docs

`doc/user/apps/gui/frotz.md`, `doc/user/apps/gui/files.md`, the Start menu page.

## Open

OPEN_QUESTIONS "Frotz (14.28)" (index format).
