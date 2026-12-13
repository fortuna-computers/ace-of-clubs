# Plan: 9.12c Help, the program

## Goal
`/sys/help`: the documentation in `/sys/doc` in a window, a tree on the left
from the README (9.12b) and the page on the right (Markdown view), with links
and Back/Forward. Read-only. In the Start menu.

**Needs** 9.12a (`/sys/doc`), 9.12b (`help_tree.h`), 9.2.17b (`ui_tree_*`),
9.2.18c (`ui_md.h`).

## Decisions
modules/apps/help.md, "Help (9.12)". For the code:
- `#define HELP_ROOT "/sys/doc"`, `#define HELP_INDEX "README.md"`.
- History: two fixed arrays of 32 entries `{page (relative to HELP_ROOT), scroll}`
  (Back drops the oldest past 32); a new visit clears Forward.
- Tree width: `client_w / 3`; the view `x = tree_w + 4`, both re-laid on resize.

## Design
- `programs/help/help.c` (window, tree, navigation) plus 9.12b's files; build
  `set(program_sources_help ${ACE_UI_MD})` plus `help_tree.c`'s folder (the
  program folder's `.c` files are compiled already, `rom.cmake:87`).
- Start like `programs/settings/settings.c:233`; usage `help [page]`, more args
  -> exit 2. Read `/sys/doc/README.md`: unreadable -> error box naming it,
  exit 1 (the firmware is broken). Parse with `help_tree_parse`; failure ->
  error box, exit 1.
- **Tree**: a "Contents" node (page `README.md`), then the parsed nodes (each
  `ui_tree_add` with `data` = the `help_node *`), top level expanded, the rest
  closed. Not lazy (no `UI_EXPAND` work).
- **Pages** (`show(page, anchor, scroll, push)`): `page` is relative to
  `HELP_ROOT`; read `HELP_ROOT/page`, `ui_md_set_text`, then the anchor
  (`ui_md_scroll_to_anchor`) or the scroll; title `Help - <node text>` (the
  node found with `help_tree_find`, "Contents" for the README, else the file's
  first heading via `ui_md_heading(0)`, else the basename); select the node with
  `ui_tree_show` + `ui_tree_select` (silent, so no loop), or `ui_tree_select(NULL)`.
  Before leaving a page, store its scroll in the Back entry. Missing page: error
  box `Can't open page: strerror`, stay where you were (at start: the README).
- **Tree events**: `UI_CHANGED` (selection by click or keys) and `UI_ACTIVATE`
  show the selected node's page, unless it is the one shown.
- **Links** (`UI_LINK`):
  1. `#x`: scroll to it, pushing history (same page, new scroll).
  2. a scheme (`[a-z]+:`) or not ending in `.md` before `#`: message box
     `External link: target`.
  3. else resolve against the current page's folder, normalize (`ace/path.h`);
     outside `HELP_ROOT` (`..` past the root): the same message box; else show it.
- **Menu**: Go (Back Alt+Left, Forward Alt+Right, Contents Alt+Home), greyed
  when empty; File (Close). No Edit, no Find.
- `programs/etc/start.menu`: `Help = /sys/help` after `Settings`.

## Steps
1. `programs/help/help.c`, the `rom.cmake` line, `start.menu`.
2. Board test `test/board/help.t`, like `settings.t`: usage (exit 2), no WM
   (exit 1), with the WM: `help` -> `wm list` shows `"Help - Contents"`;
   `help user/apps/gui/term.md` -> `"Help - term"`; `help nosuch.md` still opens
   (error box, then Contents: check the title); killed with the program; nothing
   refused in `wm.log`.
3. Docs: new `doc/user/apps/gui/help.md` (tree, links, Back/Forward, keys,
   `help [page]`), linked from `doc/user/apps/gui/README.md` and `doc/README.md`'s
   tree (it then shows up in Help itself); `doc/user/apps/gui/wm.md` if it lists
   the Start menu's entries. A screenshot (`screenshot.py -w`) if the board is
   free.
4. `.claude/modules/apps/help.md` Code map; `.claude/COVERAGE.md`: `help.t` and
   the by-hand checks below.
5. `make`, `make test`, `make board-test BOARD_TEST_ARGS="help"`; delete this
   plan; update the `TASKS.md` row.

## Tests (by hand, listed in COVERAGE)
- Click through the tree at three depths, including a leaf from a multi-link row
  (`wifi`): the page and the title follow.
- A link between pages (e.g. the gui README to `term.md`): page shown, tree node
  selected and its branch opened. An `#anchor` link, then Back: scroll restored.
- Back, Back, Forward; a new link after Back clears Forward (greyed).
- A link out of `doc/` (e.g. to `../kernel/...` or `https://`): the box.

## Open
- None.
