# Plan: text themes for every program with a text view (18.7.1a-e)

Five tasks, each its own commit. Delete this file with the last.

Decision: `modules/apps/ui.md` "Text themes (18.7.1)" (store, keys, programs, defaults, the
dialog). Needs 18.5.2b/c first (font names, `ui_font_load`, the name-based font dialog).

## Facts (checked)

- Colors are palette indices 0-15 (`doc/developer/formats.md` "The palette": bit 3 red,
  bits 2-1 green, bit 0 blue; 0 black, 15 white).
- Appearance themes, a different thing, are INI files `programs/etc/themes/*.conf` (sections
  `[wm]` `[ui]`), parsed by `programs/wm/settings/settings_theme.c` (`st_parse`): reuse its
  INI reading approach, not its keys.
- Settings: `ace_config_get(section, key, dflt, ...)` / `ace_config_set`
  (`sdk/include/ace/config.h:30-36`).
- Widgets and their colors today:
  - `ui_view` (document view: mdview, Help, web, gopherwin, gemini, wiki, rss, news, mail)
    draws with the global `ui_color()` roles: field, field text, highlight (links),
    text-disabled (dim), face (code), bevel (`sdk/ui/view/ui_view.c:162-514`); bold by
    overstrike, italic by two clipped draws (`ui_view.c:395-415`); styles in
    `view/view_internal.h:20-24`.
  - `ui_area` (notepad) uses field / field text / highlight (`sdk/ui/ui_area.c:229,369-402`).
  - `ui_term` (term) has `ui_term_set_colors(t, fg, bg)` (`sdk/ui/ui_term.h:74`); term's
    schemes and settings are `programs/wm/term/term_settings.[ch]` (`ts_config`, `ts_schemes`).
  - Frotz draws in its own widget (`programs/wm/frotz/zui.c`, `zscreen*.c`).
- Config keys that go away (decision): `term.fg`, `term.bg`, `term.font`, `notepad.font`,
  `frotz.font` (`programs/etc/system.conf` around lines 139-153; `doc/user/configuration.md`).

## 18.7.1a The theme store (sdk/ui, pure + files)

New `sdk/ui/ui_theme.h`, `ui_theme.c`:
```c
#define UI_THEME_NAME_MAX 32
typedef struct {
    char name[UI_THEME_NAME_MAX];
    int bg, fg, link, heading, code_bg, dim, sel_bg, sel_fg;   // 0-15
    int bold, italic;            // 0-15: drawn in that color, plain; -1 ("none"): the real style
    char font[UI_FONT_NAME_MAX]; // a font name (ui_font.h)
    int margin;                  // 0-32 px around the text
    int spacing;                 // 0-8 px added between lines
} ui_text_theme;

int ui_theme_parse(const char *text, ui_text_theme *t);   // [text] keys over *t; bad keys logged, skipped
int ui_theme_format(const ui_text_theme *t, char *out, size_t n);
int ui_theme_list(char (*names)[UI_THEME_NAME_MAX], int max);   // built in + yours, sorted, no duplicates
bool ui_theme_is_builtin(const char *name);                      // only in /sys (yours may shadow it)
int ui_theme_load(const char *name, ui_text_theme *t);          // /sd first, then /sys
int ui_theme_save(const ui_text_theme *t);                       // /sd/etc/textthemes/NAME.conf (mkdir -p)
int ui_theme_delete(const char *name);                           // yours only (EPERM for a built-in only)
// The program's theme: <prog>.text_theme, or dflt when unset; a missing or broken theme
// falls back to dflt, then to the built-in "light", with a log line.
int ui_theme_for(const char *prog, const char *dflt, ui_text_theme *t);
int ui_theme_set_for(const char *prog, const char *name);       // ace_config_set
```
Steps:
1. Built-in files `programs/etc/textthemes/{light,dark,sepia,green}.conf` (packed to
   `/sys/etc/textthemes/`), each commented like `programs/etc/themes/dark.conf`. Starting
   values (DEVELOP may tune them on screen): light bg 15 fg 0 link 1 heading 0; dark bg 0
   fg 15 link 7 heading 15; sepia bg 14 fg 8 link 2 heading 8; green bg 0 fg 6 link 7
   heading 6; `bold = none`, `italic = none`, font `0`, margin 4, spacing 0; code_bg, dim,
   sel_* picked to read well.
2. Theme names: `[a-z0-9_-]`, 1-31 chars (EINVAL otherwise): they are file names.
3. Host tests: parse (every key, unknown key, bad values, `none`, comments), format/parse round
   trip, name rules, list merge (a user file shadowing a built-in), `ui_theme_for` fallbacks.
   File access through a test folder (set the two folders with a test hook, as other host tests do).
4. Docs: a new `doc/developer/gui/` page for `ui_theme.h`; `doc/user/` text themes page (the
   file format, where files live, the built-ins) listed in `doc/README.md`;
   `doc/user/configuration.md` (`<prog>.text_theme`). `modules/apps/ui.md` Code map.

## 18.7.1b The widgets take a theme

1. `int ui_view_set_theme(ui_widget *w, const ui_text_theme *t);` and the same for
   `ui_area_set_theme` and `ui_term_set_theme` (0, or -1 EINVAL for the wrong widget).
   NULL: back to the global `ui_color` roles (today's look). The widget copies what it needs
   and loads the font (`ui_font_load`; on failure font 0 and a log line).
2. `ui_view`: bg, fg, link, heading (headings' fragments), code_bg (code spans and blocks),
   dim, selection; bold/italic as color: when `bold >= 0` a bold run is drawn plain in that
   color (no overstrike), same for italic; margin around the laid-out text (layout width
   shrinks by 2 * margin); spacing added to every line's height in layout (a relayout on change).
3. `ui_area`: bg, fg, selection, font, margin, spacing (bold/italic do not apply: plain text).
4. `ui_term`: default fg/bg, selection, font, margin (an inner border), bold as color (libvterm's
   bold attribute drawn in `bold` instead of the bright variant or overstrike); spacing applies
   to row height. ANSI colors stay libvterm's palette.
5. Tests: host tests for layout with margin and spacing in `ui_view` (line positions), the
   color choice per style (a pure function `view_run_color(theme, style)`), `ui_area` line
   height with spacing.
6. Docs: `ui_view`, `ui_area`, `ui_term` sections of `doc/developer/gui/`.

## 18.7.1c The shared theme dialog

```c
// View > Theme...: list of themes with a live preview of the selected one; Edit... opens the
// editor on a copy; OK stores <prog>.text_theme and copies the theme into *out. Blocking.
// The result (UI_ID_OK / UI_ID_CANCEL), or -1 and errno.
int ui_theme_dialog_run(ui_window *owner, const char *prog, const char *dflt, ui_text_theme *out);
```
1. Main dialog: list (`ui_theme_list`, built-ins marked), a preview `ui_view` showing a short
   Markdown sample (heading, paragraph with bold, italic, a link, code, a dim line) with the
   selected theme, buttons Edit..., Save as..., Delete (enabled for your themes only), OK,
   Cancel.
2. Editor: a color drop-down (9.3c1, `ui_color_dropdown` or its actual name) for each color
   key, `none` added for bold and italic; Font... (the name font dialog, 18.5.2c) with the
   name shown; margin and spacing number fields with their ranges; the preview updates on
   every change. Save as...: input box for the name (rules of 18.7.1a; overwriting asks);
   editing a built-in always saves as a new name.
3. Lua `ui.so`: not in this task (note in OPEN_QUESTIONS if wanted later).
4. Tests: `uitest` opens the dialog and checks the list and Cancel (board, `uitest.t`); host
   test of the editor's value checks.
5. Docs: dialog section of `doc/developer/gui/`; `doc/user/` text themes page (how to make one).
   Screenshot via `uidemo` (add a theme window) if cheap.

## 18.7.1d The view programs

notepad (`ui_area`), mdview, Help, web, gopherwin, gemini, wiki, rss, news, mail (`ui_view`).
For each: at start `ui_theme_for("<prog>", "light", &t)` and `ui_*_set_theme`; a View menu item
`Theme...` (create the View menu where a program lacks one) calling `ui_theme_dialog_run` and
applying the result. Notepad: View > Font... goes (the font is in the theme) and
`notepad.font` is dropped from code, `system.conf` and docs. Apply to every view a program has
(mail's reader and preview; wiki's tabs).
Tests: each program's board `.t` still passes; a board test that sets `mdview.text_theme dark`
and opens mdview without errors on stderr. Docs: each program's `doc/user/apps/gui/` page
(View > Theme...), `configuration.md` rows. Hand check (COVERAGE): each program with dark and
sepia.

## 18.7.1e term and frotz

1. term: the theme key is the program it runs: `term` alone -> `term`; `term /sys/sh/cpm` ->
   `cpm` (the command's base name). Default `dark`. Settings > Font and the fg/bg scheme
   controls in `term_settings_ui.c` go: Edit > Settings keeps scrollback etc.; View > Theme...
   added. `term.fg`, `term.bg`, `term.font` dropped (code, `system.conf`, docs);
   `ts_config`/`ts_schemes` lose what moved (update `test_term_settings.c`).
2. frotz: `ui_theme_for("frotz", "dark", ...)`; its widget draws with the theme's bg/fg (Z-machine
   colors requested by a story still win where the story sets them), font, margin, spacing,
   bold/italic colors (Z-machine bold and italic styles). View > Font... becomes View > Theme...;
   `frotz.font` dropped.
3. Tests: `test_term_settings.c` updated; board `term.t`/`frotz.t` still pass; a host test for
   the "key from the command" function.
4. Docs: `doc/user/apps/gui/term.md`, `frotz.md`, `cpm.md` (its look is the `cpm` theme),
   `configuration.md`. Hand check (COVERAGE): CP/M from the Start menu in green, plain term in dark.
