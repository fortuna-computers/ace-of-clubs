# 16.53 sh: editing lines wider than the screen

## Goal

In `sh`, a line whose prompt plus text is wider than the terminal (typed or
recalled with Up) can be edited everywhere: Left/Right, Home/End, Backspace,
Delete, Ctrl-A/E/K/U, Tab and history all keep the cursor and the screen
right across rows.

Today (`programs/sh/sh/sh_edit.c`) the editor assumes one row: Left sends
`ESC[1D`, which a VT terminal stops at column 0 (`cursor_left`,
`sh_edit.c:63`); `redraw` (`sh_edit.c:74`) starts with `\r`, so it redraws
only from the current row; Tab's list uses `SCREEN_COLUMNS 80`
(`sh_edit.c:23`).

## Decisions

See modules/apps/shell.md "2026-12-18, sh lines wider than the screen (16.53)".
What the code needs on top:

- `sh_edit_t` gets `size_t columns` (the terminal width; `sh_edit_init` sets 80)
  and `size_t cursor_row` (the row, counted from the prompt's first row, the
  terminal's cursor is on now).
- New function in `sh_edit.h`:
  `void sh_edit_set_columns(sh_edit_t *ed, size_t columns);` (0 means 80).
- `read_line_edited` in `programs/sh/sh/sh.c:708` calls, before
  `sh_edit_begin`: `struct winsize ws; sh_edit_set_columns(&ed, ioctl(0, TIOCGWINSZ, &ws) == 0 ? ws.ws_col : 0);`
  (`#include <sys/ioctl.h>`, from `sdk/include/sys/ioctl.h`).
- Prompt columns: counted like the line, one per UTF-8 character
  (`chars_between`-style over the prompt).

## Steps

1. **Geometry helpers** in `sh_edit.c`. Column of a byte position `pos`:
   `col(pos) = prompt_chars + chars_between(0, pos)`; its row is
   `col / columns`, its column `col % columns`.
2. **`move_to(ed, target_col)`**: from the terminal cursor's position
   (`cursor_row`, and the column implied by the current cursor), go up with
   `ESC[nA` or down with `ESC[nB` to the target row, then `\r` and `ESC[nC`
   for the column (no `ESC[G`: keep to the sequences the editor already uses
   plus A/B). Updates `cursor_row`.
3. **Deferred wrap.** After printing text that ends exactly at a row's end
   (`end_col % columns == 0` and `end_col > 0`), the terminal's cursor is
   still on the last column of the row above, pending. Print `\r\n` there
   (as linenoise does) so the cursor really is at column 0 of the new row,
   and count that row. This applies to `redraw` and to the echo of a
   typed character at the end of the line (`sh_edit_key`, the
   `ed->cursor == ed->len` echo path): after echoing, if the new end column is
   a multiple of `columns`, send `\r\n` and bump `cursor_row`.
4. **`redraw`**: move up `cursor_row` rows (`ESC[nA`), `\r`, `ESC[J`
   (clear to the end of the screen: also clears rows left by a longer
   previous line), print prompt and line, apply step 3, set
   `cursor_row` to the end's row, then `move_to` the cursor's column.
   Drop `ESC[K` and `cursor_left`.
5. **Left/Right** (`csi_key` 'D'/'C'): update `ed->cursor`, then
   `move_to(col(cursor))`. Within a row this may still send a short
   `ESC[1D`/`ESC[1C`; across a row it moves up/down.
6. **New line and Ctrl-C**: before the `\n` on Enter and before `^C\n`,
   move to the end of the line (`move_to(col(len))`), so output starts
   below the whole line, not inside it. `sh_edit_begin` sets
   `cursor_row = 0`. Ctrl-L (`ESC[H ESC[2J`) also sets `cursor_row = 0`
   before its redraw.
7. **Tab list**: `list_matches` uses `ed->columns`; drop `SCREEN_COLUMNS`.
   After the list, `cursor_row = 0` before the redraw (the list ended with a
   new line, the prompt starts fresh).
8. **sh.c**: the `TIOCGWINSZ` call (Decisions).
9. **Docs**: `doc/user/apps/shell/sh.md` "Keys": one sentence that long
   lines wrap and stay editable; wide characters (CJK, emoji) and escape
   sequences in `PS1` throw the cursor off. COVERAGE "Checks by hand": add
   "sh long lines" (step in Tests).

## Tests

Host tests in `programs/sh/sh/test/test_edit.c` (`make test` in `kernel/`).

Add a small fake screen next to the `out` log (about 80 lines): a width
(10 in these tests), a grid of rows, the cursor (row, col) and a pending
flag. It interprets printable bytes (UTF-8 lead bytes count, tail bytes
don't move; writing at the last column sets pending; the next printable
first wraps), `\r`, `\n` (scrolls by growing the grid), `\a` (ignored),
`ESC[nA/B/C/D` (clamped to the screen, C/D never wrap, and they clear
pending), `ESC[K`, `ESC[J`, `ESC[H`, `ESC[2J`. Checks: the cursor's
(row, col) and a row's text. `sh_edit_set_columns(&ed, 10)`, prompt `"$ "`.

1. Typing 15 characters: row 0 is `$ ` + 8 chars, row 1 the rest; the
   cursor at (1, 7).
2. Left 8 times from the end of that line: the cursor crosses to row 0
   and ends at (0, 9); ed->cursor matches. Right back across: (1, 0).
3. Exactly fills: prompt + 8 chars = 10 columns: the cursor at (1, 0),
   not pending; typing one more puts it on row 1. Same for 18 chars (two
   full rows).
4. Home and End on a 3-row line (25 chars): (0, 2) and (2, 7).
5. History: run a 25-char line, then a 3-char one; Up twice shows the long
   line across 3 rows with the cursor at its end; Down shows the short one
   with rows 1-2 blank (ESC[J cleared them).
6. Backspace at column 0 of row 1 erases the last character of row 0 and
   the line reflows (screen rows match the line).
7. Insert in the middle of row 0 of a 2-row line: the tail shifts across
   the row boundary, the cursor right after the new character.
8. Ctrl-U from the end of a 3-row line: one row left (the prompt), rows
   below blank. Ctrl-K from the middle of row 0: same rows below blank.
9. Enter on a 3-row line with the cursor on row 0: the `\n` comes after
   the cursor moved to row 2 (the screen cursor ends on row 3, col 0).
10. Width 0 to `sh_edit_set_columns` means 80: a 30-char line stays on
    one row.
11. UTF-8: a line of `é` (2 bytes each) wraps after 8 characters, not 4.
12. Existing tests keep passing (they check log substrings; adjust only
    those that checked `ESC[K` or a single-row `ESC[nD`).

Board battery: nothing new (it cannot press arrow keys in a terminal
window). Hand check, added to COVERAGE "Checks by hand": in the term
window and over the UART, type a line over two rows, run it, Up, then
Left all the way to the prompt, Home/End, insert in the middle, Backspace
across a row; recall a long line after a short one and the reverse.

## Doc pages

- `doc/user/apps/shell/sh.md` (Keys): long lines.

## Open

- A resize in the middle of a line garbles it until the next prompt
  (accepted, Decisions).
- kshell's editor (`kernel/kshell/kshell_line.c`) has the same limit; it is
  frozen, not part of this task.
