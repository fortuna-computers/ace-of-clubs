# Plan: 9.5e5 IDE Settings dialog

## Goal
Edit > Settings... (or Tools; put it last in the Edit menu): a modal dialog with pages
Editor, Colors, Layout, Run and Files on a `ui_tabs` strip; OK applies to every open tab and
saves `[ide]`. One layer (the program), one tested commit. Effort M. **Needs developed:**
9.5e4, 9.5d (`ui_code_set_options`), 9.2.20 (font dialog), 9.3c1 (color drop-down
`ui_color_dropdown_*`), 9.2.19c3 (vi mode, `ui_code_set_vi`).

## Decisions
See `modules/apps/ide.md`, Decisions, "IDE (9.5)". What the code needs beyond it:
- Files: `programs/ide/ide_conf.[ch]` (pure: the settings struct, defaults, load/save through
  `ace_config` callbacks like `ide_recent_ops`, parse and validate each key; host-tested),
  `ide_settings.c` (the dialog). The IDE reads the settings at start through `ide_conf` and
  every earlier task's `[ide]` keys move into it.
- Keys in `[ide]` (defaults in `programs/etc/system.conf` as comments, like `[term]`'s):
  - Editor: `font` (0-4, default 0), `tab_width` (1-16, 4), `tab_spaces` (yes), `vi` (no),
    `auto_indent` (yes), `line_numbers` (yes), `brackets` (yes), `folding` (yes).
  - Colors: `color_<class>` for each `ui_code_class` (0-15; unset = the widget's default),
    `color_bg`.
  - Layout: `tree_side` (left/right), `toolbar` (yes), `statusbar` (yes), `output_height`
    (px), `tree_width` (px; saved by the split's `UI_CHANGED`).
  - Run: `save_before_run` (yes), `clear_output` (yes), `lua` (`/sys/lua`).
  - Files: `md_open` (ask/editor/viewer), `reopen` (no).
  - Window: `width`, `height`; `recent1..8`.
  Bad values: warning on stderr naming the key, the default used.
- Dialog: ~420x320, the `ui_tabs` strip on top (not closable tabs), one page widget per
  tab, OK/Cancel/Restore Defaults (the current page's keys) at the bottom. Editor page: font
  (label with the name + "Change..." → `ui_font_dialog_run`), tab width (field, digits), the
  check boxes. Colors: a list of the classes with a color drop-down each (or one drop-down for
  the class selected in a list box, if the page is too small), and a small `ui_code` preview
  showing a few Lua lines with the colors live. Layout and Run and Files: radios, checks,
  fields.
- Apply (OK): validate (tab width 1-16; interpreter path exists and is a file, else an error
  box and stay), write the changed keys only (`ace_config_set`), then apply to the IDE: each
  open code tab gets font, tabs, vi, options, colors; layout changes relayout at once (tree
  side swaps the split's panes: if `ui_split` can't swap, rebuild the main split); toolbar
  and status bar shown/hidden. Write failure (no SD card): an error box naming the key,
  nothing applied (as Settings' Apply).
- Tree on the right: the main split's fixed pane becomes pane 1 with the tree in it.

## Steps
1. `ide_conf.[ch]` and its host tests in `test_ide.c` (defaults; each key's valid and
   invalid values; load through fake ops; save only the changed keys).
2. Move every `[ide]` read/write from `ide.c`, `ide_proj.c`, `ide_run.c` to `ide_conf`.
3. `ide_settings.c`; Edit > Settings...; apply to open tabs.
4. Tests: board `ide.t`: with `[ide] tab_width = 99` in the config, `ide` still starts (the
   warning on stderr names `tab_width`). By hand (`COVERAGE.md`): each page, OK applies to two
   open tabs, Cancel changes nothing, tree on the right, vi mode in the IDE.
5. Docs (same commit): `doc/user/apps/gui/ide.md` "Settings" (every key, its default, the
   page that edits it); `ide.md` Code map: `ide_conf.[ch]`, `ide_settings.c`. Delete this
   plan; mark 9.5e5 done in `TASKS.md`.
