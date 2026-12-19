# ui_code.h

The code editor: a widget for source code, with a line-number gutter, no word
wrap, tabs that line up, undo and redo, bracket matching, syntax highlighting (Lua, Teal, C, Markdown), toggling line comments, folding
of functions and comments, and find and replace.
It is the base of the IDE and the text editor.

It is apart from the other widgets: use the [shared library](../shared-libraries.md)
`uicode` (`/sys/lib/libuicode.so.1`, which needs `ui`; `USES uicode`), or build
it in with `$(ACE_UI_CODE)` (make) or `${ACE_UI_CODE}` (CMake), which bring the
widget library too.

**Look.** The text is on the `FIELD` color (`FACE` when read-only) with a sunken
bevel. The gutter on the left is on `FACE`, with the line numbers right-aligned
in `TEXT_DISABLED` (the cursor's line in `TEXT`) and a thin line at its right;
it is at least 3 digits wide and grows at line 1000, 10000... One code point is
one cell of the widget's font (`ui_widget_set_font`, the built-in fonts only); a
tab runs to the next stop of the tab width. The selection is `HIGHLIGHT`, the
cursor a blinking bar. When the cursor is next to a bracket (`()[]{}`: the one
after it first, else the one before), it and its partner (nesting counted, up to
10,000 lines away) get a 1-pixel `HIGHLIGHT` box; an unmatched bracket gets none.
The vertical scroll bar is always there, the horizontal one when the widest line
doesn't fit; the view keeps the cursor in sight, 4 cells from the side edges.
The cursor, selection and boxes show only while the widget has the focus.

**Keys** (with the focus):

| Key | Does |
|---|---|
| arrows, Ctrl+Left/Right | move by character, line or word; Up and Down keep the column (in cells) across short lines and tabs |
| Home | to the first non-blank of the line; again: to column 1 |
| End, Ctrl+Home, Ctrl+End | to the line's end, the text's start, the text's end |
| PgUp, PgDn | a page up or down |
| Shift + any move | extends the selection |
| Ctrl+A | selects all |
| Backspace, Delete | delete a character (Ctrl: a word); Backspace inside the leading spaces, with spaces for tabs, goes back to the previous tab stop |
| Enter | a new line with the same leading blanks as the line it splits |
| Tab | spaces to the next tab stop, or a tab character (`ui_code_set_tabs`); with a selection over several lines, indents those lines (an empty line stays empty) |
| Shift+Tab | outdents the cursor's line or the selected lines (one tab, or up to the tab width of spaces) |
| Ctrl+Z; Ctrl+Y or Ctrl+Shift+Z | undo; redo |
| Ctrl+X, Ctrl+C, Ctrl+V (also Shift+Del, Ctrl+Ins, Shift+Ins) | cut, copy, paste |
| Ctrl+F, Ctrl+H | `UI_CODE_FIND`, `UI_CODE_REPLACE`: the program shows its dialog |
| F3, Shift+F3 | find the last needle again, forward or backward |
| Ctrl+/ | comments or uncomments the selected lines (`ui_code_toggle_comment`) |
| Ctrl+Shift+[ , Ctrl+Shift+] | fold the innermost region around the cursor; unfold the folded region the cursor is in (see Folding) |
| Ctrl+Enter | `UI_ACTIVATE` when the program listens; otherwise it goes on to the window |

Ctrl+Tab and Ctrl+Shift+Tab are left to the window (focus). Read-only, the editing
keys do nothing and Tab and Enter go on to the window.

**Highlighting.** `ui_code_set_language` picks `"lua"`, `"teal"`, `"c"` or `"markdown"`
(no language by default: the text is plain). Each line is colored by a small
scanner of our own; the state a line ends in (inside a block comment, a long
string, a fenced block...) is kept per line, and after an edit only the lines
until the state is the same as before are read again. Colors are by class
(`ui_code_class`): `KEYWORD` blue and bold, `BUILTIN` violet, `STRING` and
`CODE` red, `NUMBER` magenta, `COMMENT` dark green, `HEADING` blue and bold,
`EMPHASIS` dark orange, `LINK` blue, `TYPE` dark orange (Teal's type names); `NORMAL` and `OPERATOR` are the field's
text color. The selection is drawn in one color, as before. Bold is drawn by
printing the text again one pixel to the right. A line shows at most 128 colored
runs (the rest of a longer line stays plain). Markdown code inside a fenced block
is not highlighted by its own language. Brackets inside strings, comments and
Markdown code don't count for the bracket match.

**Folding.** With a language set, the regions below can be folded: a [-] box (a
[+] when folded) in the gutter, in a 12-pixel column after the line numbers, marks
the first line of each. A folded region shows its first line followed by a dim
` ... `; the rest of its lines, up to and including the closing one, are hidden,
and the vertical bar counts visible rows. Regions of at least 2 lines, and they nest
(folding an outer region and unfolding it again keeps an inner fold folded):

| Language | Regions |
|---|---|
| Lua | `function ... end` (global, `local function`, methods, anonymous functions on several lines) and long comments `--[[ ]]`. Other blocks (`if`, `for`...) don't fold |
| Teal | as Lua, plus `record`, `enum` and `interface` blocks (to their `end`). A `function` after `:`, `<` or `|` on the same line is a type and opens nothing |
| C | a `{` at brace depth 0 to its `}` (a function body; also a struct or an initializer, which can't be told apart; a `{` alone on its line folds from the line above) and multi-line `/* */` comments. Lines starting with `#` are ignored |
| Markdown | a `#` heading's section, up to the next heading of the same or a higher level (or the end); a heading inside a fenced block is no heading |

Click a box to toggle it. The cursor never stays in a hidden line: Up, Down, PgUp
and PgDn step over a fold, and anything else that would put the cursor in one (Right
at the end of the first line, a find, `ui_code_set_cursor`, an undo) opens the folds
that hide it. Folding with the cursor inside the region moves it to the first line.
An edit that touches a folded region's lines, other than typing within its first
line, drops that fold, and so does one that changes the region (a deleted `end`).
Folds are not saved with the text. The regions are read again after every edit: on a
text of many thousands of lines, typing may feel slower.

**Mouse.** A click puts the cursor at the nearest boundary, Shift+click extends
the selection, a drag selects (past an edge the view scrolls a step per
movement), a double-click selects a word (a drag after it extends by words), the
wheel scrolls 3 lines. A click in the gutter selects the whole line, a drag there
whole lines. The right button opens Cut, Copy, Paste and Select All (a
`UI_CONTEXT` callback replaces it).

**Undo** groups typing into words (a blank after a word, a cursor move or a switch
between typing and deleting starts a new step); paste, cut, indenting and
replace-all are a step each. The history keeps about 256 KB of text (the oldest
steps go first). Undoing back to the point the program marked as saved
(`ui_code_set_modified(w, false)`) makes the text unmodified again.

## Functions

```c fragment
typedef struct { int line, col; } ui_code_pos;
#define UI_CODE_NO_LINE_NUMBERS 0x01
#define UI_CODE_NO_AUTO_INDENT  0x02
#define UI_CODE_NO_BRACKETS     0x04
#define UI_CODE_NO_FOLDING      0x08
int ui_code_set_options(ui_widget *w, unsigned flags);
unsigned ui_code_options(ui_widget *w);
ui_widget *ui_code_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
char *ui_code_text(ui_widget *w, size_t *len);
size_t ui_code_replaced(ui_widget *w);
int ui_code_line_count(ui_widget *w);
const char *ui_code_line(ui_widget *w, int n, size_t *len);
int ui_code_cursor(ui_widget *w, ui_code_pos *p);
int ui_code_set_cursor(ui_widget *w, ui_code_pos p);
int ui_code_select(ui_widget *w, ui_code_pos anchor, ui_code_pos cursor);
int ui_code_selection(ui_widget *w, ui_code_pos *a, ui_code_pos *b);
int ui_code_insert(ui_widget *w, const char *utf8);
int ui_code_set_tabs(ui_widget *w, int width, bool spaces);
int ui_code_set_readonly(ui_widget *w, bool on);
bool ui_code_modified(ui_widget *w);
int ui_code_set_modified(ui_widget *w, bool modified);
int ui_code_undo(ui_widget *w);
int ui_code_redo(ui_widget *w);
bool ui_code_can_undo(ui_widget *w);
bool ui_code_can_redo(ui_widget *w);
typedef enum {
    UI_CODE_NORMAL, UI_CODE_KEYWORD, UI_CODE_BUILTIN, UI_CODE_STRING, UI_CODE_NUMBER,
    UI_CODE_COMMENT, UI_CODE_OPERATOR, UI_CODE_HEADING, UI_CODE_EMPHASIS, UI_CODE_CODE,
    UI_CODE_LINK, UI_CODE_TYPE, UI_CODE_CLASS_COUNT
} ui_code_class;
int ui_code_set_language(ui_widget *w, const char *name);
const char *ui_code_language(ui_widget *w);
int ui_code_set_class_color(ui_widget *w, ui_code_class cls, int color);
int ui_code_set_class_style(ui_widget *w, ui_code_class cls, bool bold);
int ui_code_toggle_comment(ui_widget *w);
#define UI_CODE_BACKWARD 0x01
#define UI_CODE_ICASE    0x02
#define UI_CODE_WORD     0x04
int ui_code_find(ui_widget *w, const char *needle, unsigned flags);
int ui_code_find_again(ui_widget *w, bool backward);
int ui_code_replace(ui_widget *w, const char *repl);
int ui_code_replace_all(ui_widget *w, const char *needle, const char *repl, unsigned flags);
```

A position (`ui_code_pos`) is a 0-based line and a column in bytes; positions
out of range are clamped into the text (to the start of a UTF-8 sequence).

- `ui_code_new` makes an editor at `x`, `y` in `parent`, `w` x `h` pixels (0: 80
  x 25 cells of its font, plus the gutter, the scroll bar and the borders).
  The flags turn options off: `UI_CODE_NO_LINE_NUMBERS` leaves out the line
  numbers (the fold boxes stay when the language has regions),
  `UI_CODE_NO_AUTO_INDENT` makes Enter not copy the line's indentation,
  `UI_CODE_NO_BRACKETS` draws no bracket-match boxes, `UI_CODE_NO_FOLDING`
  draws no fold boxes. `NULL` and `errno` on failure (logged).
- `ui_code_set_options` replaces the flags on a live editor (the gutter and
  the view follow); `-1` with `EINVAL` for unknown bits. `ui_code_options`
  returns them. Turning folding off opens every fold; the fold keys (also vi's
  `z` commands) then do nothing and `ui_code_fold`, `ui_code_fold_all` fail
  with `ENOTSUP`. Turning it on again finds the regions again, all open.
- `ui_widget_set_text` loads a text: the cursor goes to the start, the view to
  the top, the undo history is cleared and the text is unmodified. `\r` is
  dropped (CRLF text is kept as LF). `ui_code_replaced` counts the bytes the
  last load replaced with U+FFFD (invalid UTF-8). `ui_widget_text` gives `""`
  for this widget: read the text with `ui_code_text`, which returns it joined
  with `\n`, malloc'd and NUL-ended (the length in `*len` when not `NULL`), or
  `NULL` with `ENOMEM`.
- `ui_code_line_count` is the number of lines (at least 1). `ui_code_line` gives
  line `n` without its `\n`, NUL-ended (its length in `*len`); it stays valid
  until the next edit. -1/`NULL` with `EINVAL` for a line out of range.
- `ui_code_cursor` gives the cursor. `ui_code_set_cursor` moves it (clearing the
  selection); `ui_code_select` selects from `anchor` to `cursor` (the cursor at
  `cursor`). Both scroll it into view. `ui_code_selection` gives the selection
  ordered, `*a` before `*b` (equal: none).
- `ui_code_insert` replaces the selection (or inserts at the cursor) with
  `utf8`, as one undo step; `EINVAL` for invalid UTF-8. It works when the widget
  is read-only too.
- `ui_code_set_tabs` sets the tab width (1 to 16, else `EINVAL`; default 4) and
  whether Tab inserts spaces (default) or a tab character.
- `ui_code_set_readonly` stops the user's edits (the program's calls still edit).
- `ui_code_modified` tells whether the text differs from the save point;
  `ui_code_set_modified(w, false)` puts the save point here (after saving the
  file), `true` marks the text modified with no save point.
- `ui_code_undo` and `ui_code_redo` return 1 when they did something, 0 when
  there was nothing to do; the text they changed comes back selected.
  `ui_code_can_undo` and `ui_code_can_redo` tell beforehand (for menu items).
- `ui_code_find` looks for `needle` (one line of plain text, not empty, else
  `EINVAL`) from the start of the selection, wrapping around the text once:
  `UI_CODE_BACKWARD` looks before it, `UI_CODE_ICASE` ignores the case of ASCII
  letters, `UI_CODE_WORD` matches whole words only. 1: found and selected; 0:
  not found. It remembers the needle and flags.
- `ui_code_find_again` looks for the remembered needle from the end of the
  selection (backward: before its start). 0 when there was no find yet.
- `ui_code_replace`: when the selection is the last match found, it is replaced
  with `repl` (one undo step); then the next match is found: 1 found and
  selected, 0 not.
- `ui_code_replace_all` replaces every match of `needle` (remembered as by
  `ui_code_find`), as one undo step, and returns the count.

- `ui_code_set_language` sets the language by name, or none with `NULL`
  (`EINVAL` for another name). Mapping file names to languages is the program's.
  `ui_code_language` gives the name, `NULL` for none.
- `ui_code_set_class_color` sets a class's color (palette index 0-15, else
  `EINVAL`), `ui_code_set_class_style` its weight. They change this widget only.
- `ui_code_toggle_comment` does what Ctrl+/ does: on the selected lines (the last
  one not when the selection ends at its column 0) or the cursor's line, if every
  non-blank line starts with the language's line comment (`-- ` for Lua, `// `
  for C; the bare `--`/`//` counts too) it takes the comment and one following
  space off; otherwise it puts the comment at the least indent of the non-blank
  lines. Blank lines stay as they are. One undo step; the selection stays on the
  same lines. It does nothing (returns 0) with no language, in Markdown, or when
  all lines are blank. The key does nothing when the widget is read-only; the call
  works anyway.

- `ui_code_fold(w, line, folded)` folds or unfolds the region starting at `line`
  (0-based; the outermost one when several start there). -1 with `ENOENT` when no
  region starts there, or when there is no language. A cursor in the hidden lines
  moves to the first line. `ui_code_fold_all` folds or unfolds every region.
  `ui_code_folded` tells whether the region starting at `line` is folded. They don't
  emit events.

Every function takes a widget made by `ui_code_new`; any other widget gives -1
(`false`, `NULL`) with `EINVAL`. Errors are logged.

## vi mode

`ui_code_set_vi(w, true)` makes the keys follow vi (off by default). The widget
edits the text and the `:` / `/` line; the program draws what vi shows around
it: the mode, the line being typed and messages (`UI_CODE_VI_STATUS`).

```c
typedef enum { UI_CODE_VI_NORMAL, UI_CODE_VI_INSERT, UI_CODE_VI_REPLACE, UI_CODE_VI_VISUAL,
               UI_CODE_VI_VISUAL_LINE, UI_CODE_VI_PENDING, UI_CODE_VI_CMDLINE } ui_code_vi_mode;
typedef struct {
    ui_code_vi_mode mode;   // PENDING: a count, operator or prefix is typed
    const char *cmdline;    // ":wq", "/foo"; "" when none
    int cmd_cursor;         // byte offset in cmdline
    const char *message;    // "" when none
} ui_code_vi_info;
int  ui_code_set_vi(ui_widget *w, bool on);
bool ui_code_vi(ui_widget *w);
int  ui_code_vi_status(ui_widget *w, ui_code_vi_info *s);
```

- `ui_code_set_vi(w, true)` starts in normal mode; `false` ends a pending command
  and an open insert session. Unlike the other calls, it emits `UI_CODE_VI_STATUS`
  (after `false`: normal, no line, no message), so a status bar always matches.
- `ui_code_vi_status` fills `s`; the strings stay valid until the next key.
- Keys: motions with counts, the operators `d c y > <`, `v` and `V`, insert and
  replace modes (`i a o I A O R`, `r`), `u` and Ctrl+R, `.`, text objects (`iw aw`,
  brackets, quotes), `f t F T ; ,`, `%`, and regular-expression search `/ ? n N * #` (see below). Ctrl+Z
  and Ctrl+Y undo and redo. `zc zo za` close, open and toggle the fold at the
  cursor, `zM` and `zR` close and open all. Esc is always taken (it never cancels a
  dialog). Keys vi has no use for (Ctrl+Tab, F3...) bubble; insert mode keeps the
  widget's arrows, Home, End, Page keys and clipboard keys.
- Cursor: a steady block (an underline in replace mode) outside insert mode; visual
  modes highlight the selection, the cursor's character included.
- Mouse: outside insert mode a click puts the cursor on a character, a drag or a
  double-click selects (visual mode).
- Search patterns are extended regular expressions as in `/sys/sh/vi` (neatvi's
  engine): `+ ? | ( ) {}` need no backslash, `[...]`, `^ $`, `\<` `\>` (word
  start and end; there is no `\w`), UTF-8 aware. A match stays within one line (an
  empty line matches `^$`, and `:%s/^/# /` reaches it), search is case-sensitive, and a bad pattern shows
  "Invalid pattern: ...". `/` with an empty pattern reuses the last one; `*` and `#`
  search `\<word\>` for the word at or after the cursor, forward and backward.
- `:s/re/new/[g][i]` substitutes on the cursor's line, `:%s/re/new/[g][i]` on all
  lines; any character after `s` can be the delimiter (`:s#a/b#c#`). In `new`, `&` is
  the match, `\1`-`\9` the groups, `\&` and `\\` the characters themselves; `\n` is
  not supported. `g` replaces every match in a line, `i` ignores case. An empty `re`
  reuses the last search pattern, which `:s` also sets for `n`. The message is "N
  substitutions on M lines" or "Pattern not found: re"; the cursor goes to the last
  changed line, and one `u` undoes the whole command. No other ranges and no `c`
  flag; `.` does not repeat a `:s`.
- `:<number>` goes to a line. Any other `:` command reaches the program as
  `UI_CODE_COMMAND` with the text after the colon (`"w"`, `"wq"`, `"e foo.lua"`);
  with no callback the message is "Not an editor command: <cmd>". The event comes
  after the status event, last, so the program may close the window on it.
- Clipboard: yanks and deletes also go to the clipboard. `p` pastes the clipboard
  when something else than the widget put its text there, else the register
  (so line-wise yanks paste as lines).
- vi edits ignore `ui_code_set_readonly`. Setting a new text with `ui_widget_set_text`
  resets the vi state (mode, register, `.`).

## Events

The program's own calls never emit, except `ui_code_set_vi`.

| Event | When (`arg`) |
|---|---|
| `UI_CHANGED` | the user edited the text (NULL) |
| `UI_CODE_CURSOR` | the user moved the cursor or the selection, or an edit moved it (NULL) |
| `UI_CODE_FIND` | Ctrl+F: show a find dialog, then call `ui_code_find` (NULL) |
| `UI_CODE_REPLACE` | Ctrl+H: show a replace dialog, then call `ui_code_replace`... (NULL) |
| `UI_CODE_CTRL_CLICK` | Ctrl+click in the text (not the gutter, no Shift, not a double-click): the cursor has moved there, nothing is selected, and a drag does not follow (`const ui_code_pos *`, the position; valid during the call). Without a callback it is a plain click. Also in vi mode |
| `UI_ACTIVATE` | Ctrl+Enter (NULL) |
| `UI_CODE_VI_STATUS` | vi mode: the mode, command line or message changed, also by `ui_code_set_vi` (`const ui_code_vi_info *`) |
| `UI_CODE_COMMAND` | vi mode: a `:` command for the program (`const char *`, without the colon) |

## Example

```c
#include <stdio.h>
#include <ui.h>
#include <ui_code.h>

static ui_widget *status;

static void on_cursor(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    ui_code_pos p;
    ui_code_cursor(w, &p);
    char text[48];
    snprintf(text, sizeof text, "Ln %d, Col %d%s", p.line + 1, p.col + 1,
             ui_code_modified(w) ? " *" : "");
    ui_widget_set_text(status, text);
}

int main(void)
{
    if (ui_init() < 0)
        return 1;
    ui_window *win = ui_window_new("Code", 400, 250, 0);
    ui_widget *code = ui_code_new(win, 10, 10, 380, 200, 0);
    status = ui_label_new(win, 10, 220, 380, 0, "Ln 1, Col 1");
    if (win == NULL || code == NULL || status == NULL)
        return 1;
    ui_widget_set_text(code, "function hello()\n\tprint(\"hi\")\nend\n");
    ui_code_set_tabs(code, 4, false);
    ui_on(code, UI_CODE_CURSOR, on_cursor, NULL);
    ui_on(code, UI_CHANGED, on_cursor, NULL);
    ui_widget_focus(code);
    int r = ui_run();
    ui_exit();
    return r < 0;
}
```
