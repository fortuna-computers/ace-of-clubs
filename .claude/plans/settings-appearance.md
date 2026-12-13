# Plan: Settings app, shell + Background + Appearance (task 9.4f-a)

Needs the widget library (`sdk/ui/ui.h`: list, drop-down, radio, label, button,
group box, message box, custom widgets with `ui_draw_*`). Decisions: DECISIONS
"Settings app (9.4f)" (Andre, 2026-12-08). Second half: `settings-system.md`
(9.4f-b, Date & time and System pages), built on what this task makes.

## Goal

`/sys/settings`: one fixed-size window "Settings" with a **category list** on
the left and the selected page's widgets on the right. This task builds the
window, the page mechanism (Apply / Revert / Restore defaults, unsaved-edit
prompt) and two pages: **Background** and **Appearance**. Started from a
"Settings" item in the Start menu.

## Decisions (Andre)

- C program on `sdk/ui` (the Lua binding isn't built yet), like `wificonf`.
- Layout: a list of pages on the left (`ui_list`), the page on the right; a page
  is a container widget whose children are shown/hidden as a whole
  (`ui_widget_show` on the page's parent widget). Fixed-size window.
- Pages, in list order: Background, Appearance, Date & time, System. This task
  adds only the first two to the list; 9.4f-b adds the others. (Terminal
  settings are **not** here: they go in `term` itself, task 9.3c. Input waits
  for the card, task 9.4f-c.)
- **Apply / Revert** buttons under each page. Edits stay in the window until
  Apply, which writes the page's keys to `/sd/etc/system.conf`
  (`ace_config_set`) and applies them (for these two pages: `wm_theme_reload()`,
  so the WM repaints and every ui app gets `THEME_CHANGED`). Revert reloads the
  page from config. Apply and Revert are disabled while the page has no edits.
- **Unsaved edits**: switching page, or closing the window, with edits on the
  current page asks with a message box: Apply / Discard / Cancel (Cancel stays
  on the page; for the list, put the selection back on the current page).
- **Restore defaults** button per page: confirm (Yes/No), then
  `ace_config_unset` every key of the page in `/sd` so the built-in `/sys`
  values count again, reload, and apply.
- **Background page**: the existing `[wm]` keys only (no wallpaper image, no
  new patterns): `desktop` (color), `desktop_pattern` (radio: none / dots /
  checker), `desktop_pattern_color` (color; disabled when the pattern is
  none), and a **preview** box (a custom widget drawing the desktop color and
  pattern as the WM does: `git show 3ff2db9:doc/wm.md` "The theme": dots = one pixel every 4,
  rows offset; checker).
- **Appearance page**: a **theme** drop-down (presets) plus **every key**:
  - Theme presets are **files**: `/sys/etc/themes/*.conf` (built in, from
    `programs/etc/themes/`) and the user's `/sd/etc/themes/*.conf`, INI like
    `system.conf` with `[wm]` and `[ui]` sections. The name shown is the file
    name without `.conf`, first letter upper-case (`high-contrast.conf` ->
    "High-contrast"). Picking one fills the page's fields (not applied until
    Apply). A user file with the same name as a built-in one replaces it in
    the list. The app parses these files itself (`<ace/config.h>` only reads
    `system.conf`).
  - Every key: the `[wm]` color keys **except** the desktop ones (Background)
    and `clock_format` (Date & time, 9.4f-b): `bar`, `bar_text`, `menu`,
    `menu_text`, `menu_disabled`, `highlight`, `highlight_text`, `edge`,
    `bevel`, `shadow`, `title`, `title_text`, `title_focused`,
    `title_focused_text`; the `[ui]` keys `face`, `text`, `bevel_dark`,
    `field`, `field_text`, `focus`; and `wm.font` (drop-down 0-4).
  - Shown as a list of roles (label "Menu bar", "Menu bar text"... with the
    key in the list row or a hint label) plus one **color drop-down** (items
    "0".."15", and "none" for `bevel` and `shadow` only) and a **swatch** (a
    small custom widget filled with the color) for the selected role. Picking
    a color changes the role's pending value.
  - The theme drop-down shows "Custom" when the fields match no theme.
- Start menu: `Settings = /sys/settings` in `programs/etc/start.menu`, at the
  top level after `Terminal`. A plain entry (a second click starts a second
  copy; see Open).
- Outside the WM: message on stderr, exit 1; any argument: usage, exit 2 (as
  `wificonf`).

## Code layout (proposal; DEVELOP may adjust names)

- `programs/settings/settings.c`: `main`, the window, the category list, the
  Apply/Revert/Restore buttons and the unsaved-edit prompt.
- `programs/settings/settings_page.[ch]`: the page interface: a struct per
  page with `name`, the list of `(section, key)` it owns, `build(parent)`,
  `load()` (fill widgets from the model), `apply_effects()` (e.g. theme
  reload). Pages register in a table in `settings.c` (data, so 9.4f-b only
  adds rows).
- `programs/settings/settings_model.[ch]`: **plain C, host-tested**: a set of
  keys with loaded and pending values; `dirty`, `set_pending`, `revert`, the
  list of keys to write on Apply (only those that changed), "matches theme".
  Reads and writes through two function pointers (get/set/unset) so host
  tests use a fake config.
- `programs/settings/settings_theme.[ch]`: **plain C, host-tested**: parse a
  theme file (text in, `[wm]`/`[ui]` key-value pairs out); validation of a
  color value (`0`-`15`, `none` where allowed); theme name from file name;
  merge of the two directories.
- `programs/settings/page_background.c`, `page_appearance.c`: the pages;
  the preview and swatch widgets (a few lines of `ui_draw_rect` each).
- `programs/settings/test/test_settings.c`: host tests, added to `make test`
  the way `programs/wificonf/test/test_wificonf.c` is.
- `programs/etc/themes/classic.conf`, `dark.conf`, `high-contrast.conf`.

## Steps

1. Create `.claude/modules/apps/settings.md` with the module's purpose, a
   **Code map** (file -> one-line purpose) and its behavior (this plan's
   decisions as built); add it to `design.md`'s module index. Same commit.
2. `settings_model` and `settings_theme` with their host tests.
3. Theme files. `classic.conf` holds exactly the `[wm]`/`[ui]` defaults of
   `programs/etc/system.conf` (a host test checks they match, so a default
   change can't drift silently). `dark.conf` and `high-contrast.conf`: pick
   colors from the card palette (`~/prj/fortuna-graphics-card`,
   `tools/fvb-convert/fortuna.pal`); Andre judges them on the board. A comment
   header in each like `system.conf`'s. Check that `rom.cmake` copies a
   subfolder of `programs/etc/`; if not, add it (build file: part of this
   task).
4. `settings.c` window and page mechanism; the Background page with preview.
5. The Appearance page.
6. `start.menu` entry.
7. Board test `test/board/settings.t` (pattern of `wificonf.t`): usage (exit
   2), no WM (exit 1), with the WM spawned: the window "Settings" appears in
   `wm list`, nothing refused in the WM's log, the program killed and the
   window gone; `ls /sys/etc/themes` lists the three files. Run it with
   `BOARD_TEST_ARGS="settings"` plus host `make test`.
8. Delete this plan; commit with `Decisions:` / `Open questions:`.

## Tests (host, `test_settings.c`)

- Model: a fresh model is clean; set then set back to the loaded value is
  clean again; Apply writes only changed keys, in page order; a failing set
  (fake returns -1 ENOENT) stops and reports the key and errno, keys already
  written stay written and are now the loaded values; revert drops pending
  values; Restore unsets every key of the page, also unchanged ones.
- Theme parser: sections and keys; comments (`#`, `;`) and blank lines;
  spaces around `=`; keys outside `[wm]`/`[ui]` ignored; a `[wm]` desktop key
  or `clock_format` in a theme is **ignored** (they belong to other pages);
  unknown keys ignored with a warning count; a bad color (`16`, `-1`, `x`,
  `none` for a key that can't be none) rejects that key, not the file; a
  missing key keeps the current value (a partial theme changes only what it
  names); CRLF line ends; an empty file; a line without `=`.
- Theme names: `classic.conf` -> "Classic", `high-contrast.conf` ->
  "High-contrast"; non-`.conf` files skipped; a user file replaces the
  built-in one of the same name; list sorted by name.
- "Matches theme": fields equal to a theme give its name; any difference
  gives "Custom".
- `classic.conf` equals `system.conf`'s defaults for every key it has, and has
  every key the Appearance page owns.

## By hand (Andre, on the board)

- Background: each pattern and color, the preview matches the desktop after
  Apply; pattern color disabled with "none".
- Appearance: each theme, then Apply: the WM and open ui apps (`uidemo`)
  recolor live; Revert; Restore defaults; font 0-4.
- Unsaved edits prompt on page switch and on close (Apply / Discard /
  Cancel).
- No SD card: Apply shows the error (e.g. "Can't save wm.bar: no SD card")
  and nothing is applied.

## Open (provisional; record in OPEN_QUESTIONS as built)

- One copy at a time isn't enforced (plain `start.menu` entry; the WM's
  `start_open_app` raise is only for `wificonf`).
- Themes don't carry the background (desktop keys ignored in theme files).
- Color picking is a numbered drop-down plus a swatch, not a grid of swatches.
- The look of Dark and High-contrast.
- Window size: DEVELOP picks it from the font table and the Appearance page's
  needs (about 460 x 320 expected); fixed.
