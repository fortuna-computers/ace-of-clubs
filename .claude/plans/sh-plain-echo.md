# 16.54 sh: plain echo again (follow-up of 16.53)

## Goal

Since 16.53 (`745698f`) `sh`'s line editor sends cursor moves that change
nothing and forces `\r\n` when a row fills: after each prompt it sends
`\r\x1b[nC`, and a typed line over one row comes back with a `\r\n` inside.
The board runner checks the echo of every typed line
(`test/board/run.py` `Board.enter`/`echoed`, `clean(...).endswith(line)`), so
every board test file fails in its setup ("sh's echo of the typed line was
wrong 5 times"). Make the bytes `sh` sends for plain typing the typed bytes
again, keeping 16.53's multi-row editing.

## Decisions

See modules/apps/shell.md "2026-12-18, sh lines wider than the screen
(16.53)" (updated for 16.54: plain echo, deferred wrap tracked). The runner
(`run.py`) is not changed.

What the code needs (`programs/sh/sh/sh_edit.c`, `sh_edit.h`):

- `sh_edit_t` gets `bool pending`: the terminal's cursor sits on the last
  column of `cursor_row` in the deferred-wrap state (output ended exactly at
  a row's end). Also `size_t cursor_col`, the terminal's column, so a move
  to where the cursor already is sends nothing.
- State after printing text that ends at screen column `end` (counted from
  the prompt's start, as `column_of`): if `end > 0 && end % columns == 0`,
  `pending = true`, `cursor_row = end / columns - 1`,
  `cursor_col = columns - 1`; else `pending = false`,
  `cursor_row = end / columns`, `cursor_col = end % columns`.
- No forced `\r\n` anywhere (drop it from `redraw` and from the echo path in
  `sh_edit_key`; `last_char_complete` goes if nothing else uses it).

## Steps

1. **`move_to(ed, col)`**: target row `col / columns`, column
   `col % columns`. If `!pending` and the target equals
   (`cursor_row`, `cursor_col`): send nothing. If `pending` and `col` is the
   end column that caused it (target row = `cursor_row + 1`, column 0):
   send nothing (the next typed character wraps by itself). Otherwise as
   today: vertical move from `cursor_row`, `\r`, `ESC[nC` when the column is
   above 0; then `pending = false` and update row/column. (A vertical move
   or `\r` ends the deferred-wrap state on VT terminals, xterm and libvterm
   alike.)
2. **Echo at the end** (`sh_edit_key`, `ed->cursor == ed->len`): send only
   the typed byte(s), then set the state from the new end column (rule in
   Decisions). A UTF-8 continuation byte changes no column.
3. **`redraw`**: vertical move up from `cursor_row` to 0, `\r\x1b[J`, prompt
   and line, state from the end column, then `move_to(cursor)`: nothing more
   is sent when the cursor is at the end.
4. **Enter and Ctrl-C**: `move_to_end` (usually sends nothing), then `\n` /
   `^C\n` as now. From the pending state the TTY's `\r\n` (ONLCR) lands on
   column 0 of the next row: no blank line (16.53 left one; that note in its
   commit is now obsolete).
5. **Docs**: `doc/user/apps/shell/sh.md` needs no change unless it mentions
   the blank line; update the shell.md Code map line for `sh_edit.c` if it
   describes the `\r\n`.

## Tests

Host (`programs/sh/sh/test/test_edit.c`, `make test` in `kernel/`). The fake
screen from 16.53 must model deferred wrap (writing the last column sets
pending; the next printable wraps first; `\r`, `\n` and cursor moves clear
it); fix it if it does not.

1. Plain echo: after `sh_edit_begin`, clear the log; type a 100-character
   ASCII line at width 80: the log is exactly those 100 bytes.
2. Same with a UTF-8 line (`é` x 50 at width 10): the log is exactly the
   typed bytes.
3. The prompt: `sh_edit_begin` with `"$ "`: the log ends with `"$ "`
   (nothing after it).
4. Enter at the end of a typed line: only `"\n"` is sent.
5. A line that ends exactly at a row's end (prompt + 8 chars at width 10):
   no bytes beyond the typed ones; on the fake screen the cursor is pending
   on (0, 9); one more character lands at (1, 0).
6. Left from that pending end: the cursor lands on the last character
   (0, 9), not pending; Right brings it back; typing then inserts correctly.
7. Enter from a pending end: the fake screen's cursor ends at (1, 0)
   with no blank row (with ONLCR modeled: the test's `out` turns `\n` into
   `\r\n`, as the TTY does).
8. All 16.53 tests still pass (adjust only those that expected the forced
   `\r\n` or a cursor at (1, 0) instead of pending at (0, 9)).

Board (needs 16.55: the test mode switch): `BOARD_TEST_ARGS="sh ntp sbase"
make board-test`. All three must pass their setup with 0 retyped lines
reported for the echo. If the board can't run, skip the item (the dev rule
in DECISIONS "Board runs that cannot run (16.55)").

## Open

- Nothing new.
