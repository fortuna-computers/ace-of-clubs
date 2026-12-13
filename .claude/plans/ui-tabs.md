# Plan: 9.5a Tab strip widget (`ui_tabs`)

## Goal
A library widget in `sdk/ui/` showing a row of tabs: the IDE's open files (9.5e2) and
the pages of its Settings dialog (9.5e5), and later Notepad, Settings and others. It only draws
and reports the tabs: the program shows and hides its own page widgets. One layer (the
library), one tested commit. Effort M.

## Decisions
See `modules/apps/ui.md`, Decisions, "Tabs, split and folder picker (9.5a-c) planned". What
the code needs beyond it:

```c
// ---- Tab strip (task 9.5a) --------------------------------------------------
// A row of tabs; height from the font (ui_tabs_height). w 0: the parent's width.
// Not focusable: the program switches tabs from its own keys (ui_tabs_select).
ui_widget *ui_tabs_new(ui_widget *parent, int x, int y, int w);
int ui_tabs_height(int font);                       // the strip's height for a font
// Add at the end / insert at index (0..count). The new index, or -1 and errno.
// Adding doesn't select (the first tab added to an empty strip is selected, silently).
int ui_tabs_add(ui_widget *t, const char *utf8, intptr_t data);
int ui_tabs_insert(ui_widget *t, int index, const char *utf8, intptr_t data);
// Removing the selected tab selects the next one, else the previous, silently.
int ui_tabs_remove(ui_widget *t, int index);
int ui_tabs_count(ui_widget *t);
int ui_tabs_selected(ui_widget *t);                 // -1: none (empty strip)
int ui_tabs_select(ui_widget *t, int index);        // silent; scrolls it into view
int ui_tabs_find(ui_widget *t, intptr_t data);      // first index with data, or -1
const char *ui_tabs_text(ui_widget *t, int index);
intptr_t ui_tabs_data(ui_widget *t, int index);
int ui_tabs_set_text(ui_widget *t, int index, const char *utf8);
int ui_tabs_set_modified(ui_widget *t, int index, bool on);   // draws a "•" before the text
int ui_tabs_set_closable(ui_widget *t, int index, bool on);   // a × box; default off
```
Events (append at the end of `ui.h`'s widget events): `UI_TAB_CLOSE` (arg `int *`: the tab's
index; the program decides and calls `ui_tabs_remove` itself). `UI_CHANGED` (arg NULL) when
the user picks a tab; the comment on `UI_CHANGED` gains "tabs". Bad index: -1 EINVAL (logged
by `ui__fail`), as the list box.

## What exists (don't rebuild)
- "Adding a widget" in `modules/apps/ui.md` (sources, `ui_internal.h` section, host test
  list in `kernel/Makefile`, uitest, uidemo, docs).
- The list box `sdk/ui/ui_list.c` is the model for items with text + `intptr_t` data, cut text
  (`ui__draw_cut`), theme colors and paint. The middle button: `ui_mouse` (the terminal's
  middle-click paste in `sdk/ui/term/ui_term.c` shows how it is read).

## Steps
1. **`sdk/ui/ui_tabs.c`** (new; touch `kernel/main/rom.cmake`): state = a growable array of
   {text (malloc'd), data, modified, closable}, `sel`, `first` (the first tab shown), `font`.
   - Geometry (pure helpers, `ui__tabs_layout`, so the tests can check them): height
     `cell_h + 6`; a tab's width = `PAD + ["• "] + text + [GAP + 9 (×)] + PAD`, clamped to
     6..24 cells (text cut with `...`). Tabs from `first` left to right; when they don't all
     fit, two 12-px arrow buttons ◀ ▶ at the right end (◀ disabled at `first` 0, ▶ when the
     last tab is fully shown).
   - Paint: background `FACE`; the selected tab raised (bevel, no bottom line, joined to the
     page below), the others flat with a bottom line in `EDGE`; "•" in `HIGHLIGHT`; × a 9x9
     box with an x drawn by lines; arrows as triangles.
   - Mouse: left press on a tab selects it (`UI_CHANGED` if it changed; scrolls it fully into
     view); press on × emits `UI_TAB_CLOSE` (no selection change); middle press on a closable
     tab emits `UI_TAB_CLOSE`; arrows scroll `first` by one; the wheel scrolls by one.
   - `ui_tabs_select`/remove/insert keep `first` so the selected tab is visible; resizing
     (`UI_MSG_RESIZE`) too.
   - Callback guard: after `ui_emit`, re-read `count`/`sel` (the callback may remove tabs).
2. **`ui.h`**: the section above after the progress bar's; `UI_TAB_CLOSE` in the event enum.
3. **Host tests** `sdk/ui/test/test_ui_tabs.c` (fake backend; add to `kernel/Makefile`'s test
   list): add/insert/remove indices; first tab auto-selected silently; removing the selected
   (middle, last, only) tab; find by data; click selects and emits once (clicking the selected
   tab emits nothing); × click emits `UI_TAB_CLOSE` with the index and doesn't select; middle
   click closes only closable tabs; overflow: arrows appear, ▶ scrolls, select scrolls into
   view, widening the strip hides the arrows; widths clamped (long text cut, short text
   6 cells); modified adds the dot width; bad index → -1 EINVAL; a callback that removes tabs
   during `UI_CHANGED` doesn't crash.
4. **Board/by hand**: `uitest` `test_tabs()` (create, add 3, select, remove; counts and
   selection); `uidemo` window "tabs": a strip over three labels shown/hidden by
   `UI_CHANGED`, closable tabs, 12 tabs to show the arrows.
5. **Docs (same commit)**: `doc/developer/gui/ui-widgets.md` new "## Tab strip" (API, events,
   look, what the program does: pages, closing); `modules/apps/ui.md` Code map: `ui_tabs.c`.
   Delete this plan; mark 9.5a done in `TASKS.md`.

## Open
- No keyboard focus on the strip (the program binds keys, e.g. the IDE's Alt+, / Alt+.).
- No drag reordering, no tab tooltips (full path), no icons.
