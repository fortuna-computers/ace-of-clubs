# ui_theme.h

Text themes: the colors, font, margin and spacing of a program's text view, kept in files and
shared by every program (Notepad, the Markdown and web viewers, `term`, ...). They are not the
Appearance themes of the [Settings](../../user/apps/gui/settings.md) app, which style the whole
system. The header is part of the widget library (`#include "ui_theme.h"`); the functions need no
`ui_init`. The user's view of the files is [Text themes](../../user/text-themes.md).

```c fragment
#define UI_THEME_NAME_MAX 32
typedef struct {
    char name[UI_THEME_NAME_MAX];
    int bg, fg, link, link_off, heading, code_bg, dim, sel_bg, sel_fg;   // 0-15
    int bold, italic;            // 0-15, or -1: the real style
    char font[UI_FONT_NAME_MAX]; // a font name (ui_font.h)
    int margin;                  // 0-32 px
    int spacing;                 // 0-8 px
} ui_text_theme;

bool ui_theme_name_ok(const char *name);
int  ui_theme_parse(const char *text, ui_text_theme *t);
int  ui_theme_format(const ui_text_theme *t, char *out, size_t n);
int  ui_theme_list(char (*names)[UI_THEME_NAME_MAX], int max);
bool ui_theme_is_builtin(const char *name);
bool ui_theme_is_yours(const char *name);
int  ui_theme_load(const char *name, ui_text_theme *t);
int  ui_theme_save(const ui_text_theme *t);
int  ui_theme_delete(const char *name);
int  ui_theme_for(const char *prog, const char *dflt, ui_text_theme *t);
int  ui_theme_set_for(const char *prog, const char *name);
```

A theme is the file `NAME.conf` with a `[text]` section, in `/sys/etc/textthemes` (built in:
`light`, `dark`, `green`) or `/sd/etc/textthemes` (yours; a file named like a built-in
one replaces it). Colors are [palette](../formats.md#the-palette) indices.

- `ui_theme_name_ok`: a name is 1-31 characters of `a-z 0-9 _ -` (it is a file name). The
  functions below that take a name return -1 and set `EINVAL` for any other.
- `ui_theme_parse` reads the `[text]` keys of `text` over `*t`: what the text leaves out stays as
  it was, and `t->name` is not touched. A bad line (unknown key, a value out of range, no `=`) is
  logged and skipped; the function returns how many lines it skipped (0: all good).
  `bold` and `italic` take a color or `none`; `font` takes `0`-`4` or an absolute path.
- `ui_theme_format` writes `t` as a theme file with every key and returns its length (-1 and
  `ENOSPC` when `n` is too small). `ui_theme_parse` reads it back to the same values.
- `ui_theme_list` fills `names` (at most `max`) with the built-in and your themes: sorted, no
  duplicates. It returns how many.
- `ui_theme_is_builtin` is true when a file of that name is in `/sys`, even if yours shadows it.
- `ui_theme_is_yours` is true when a file of that name is in `/sd/etc/textthemes`: the themes
  `ui_theme_delete` can delete.
- `ui_theme_load` reads `/sd` first, then `/sys`, starting from the `light` values, so a short
  file is fine. -1 and `ENOENT` when neither has it.
- `ui_theme_save` writes `/sd/etc/textthemes/<t->name>.conf`, making the folders. It fails with
  `ENODEV` or `EIO` when there is no card or the write fails.
- `ui_theme_delete` removes your file; a built-in theme it shadowed shows again. -1 and `EPERM`
  for a name that is only built in, `ENOENT` for one that does not exist.
- `ui_theme_for(prog, dflt, &t)` is what a program calls at start: the theme named by the setting
  `<prog>.text_theme` (`[prog]` section, key `text_theme`, see
  [Configuration](../../user/configuration.md)), or `dflt` when unset. A theme that is missing
  falls back to `dflt`, then to `light`, then to the same values compiled in, each with a log
  line, so the result is always usable. It fails only for a bad `prog` or `dflt` (`EINVAL`).
- `ui_theme_set_for(prog, name)` stores the setting.

```c fragment
ui_text_theme t;
ui_theme_for("mdview", "light", &t);   // nothing to check: it falls back by itself
```

## Who uses a theme

The widgets take a theme with `ui_view_set_theme` ([ui-view.md](ui-view.md)),
`ui_area_set_theme` ([ui-widgets.md](ui-widgets.md)) and `ui_term_set_theme`
([ui-term.md](ui-term.md)); each copies it, so the `ui_text_theme` can live on the stack.

## The theme dialog

```c
#include <ui_view.h>
int ui_theme_dialog_run(ui_window *owner, const char *prog, const char *dflt, ui_text_theme *out);
```

The View > Theme... dialog every program with a text view uses. It lives in the document view's
library (`USES uiview`, `ui_view.h`) because its preview is a `ui_view`. It blocks like
`ui_dialog_run`.

The dialog shows the themes (built-in ones marked "(built-in)", yours that replace one marked
"(yours)") and a live preview: a heading, bold, italic, code, a link, an inactive link, a rule, a task list and a
code block in the selected theme. It starts on the program's theme (`ui_theme_for(prog, dflt)`).

| Button | What it does |
|---|---|
| Edit... | Opens the editor on the selected theme: a color drop-down for each color key (bold and italic also take `none`), the font (the font dialog; the name is shown), margin and spacing, and the preview, which changes as you edit. **Save** writes the theme (not for a built-in one); **Save as...** asks a name. Cancel drops the changes. |
| Save as... | A copy of the selected theme under a new name. |
| Delete | Deletes your theme after asking; a built-in theme it replaced shows again. Off for a built-in theme. |
| OK | Stores the pick as `<prog>.text_theme` and copies it into `*out`. |
| Cancel | Changes nothing. |

A name is 1-31 characters of `a-z`, `0-9`, `_` and `-`; a built-in theme's name is refused
(a built-in theme is never overwritten), and replacing one of yours asks first. Margin 0-32 and
spacing 0-8: a number out of range is refused when you save.

`out` may be `NULL`. The result is `UI_ID_OK` or `UI_ID_CANCEL`; -1 and `EINVAL` for a bad `prog` or
`dflt`, `ENOMEM`, `ENOENT` (no theme file at all), or `ECANCELED` when the owner goes away
while it is open. The dialog does not change any widget: apply the result with
`ui_view_set_theme` (and its siblings).

```c fragment
ui_text_theme t;
ui_theme_for("mdview", "light", &t);
ui_view_set_theme(view, &t);
// View > Theme...
if (ui_theme_dialog_run(win, "mdview", "light", &t) == UI_ID_OK)
    ui_view_set_theme(view, &t);
```
