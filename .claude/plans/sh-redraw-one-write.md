# Plan 18.7.2: no flicker on Backspace (sh's line editor writes once per key)

## Goal
In the terminal window, Backspace (and every other edit that redraws the line) makes the line
flicker. Make each key's output reach the terminal as one write.

## Decisions
shell.md "One write per key in the line editor (18.7.2)".

## Cause (checked in the code)
- `programs/sh/sh/sh_edit.c:146` `redraw()` sends `\r\033[J` (clear to the end of the screen),
  then the prompt, then the line, then cursor moves. Each `put()` (`:25`) is a separate
  `ed->out` call, and sh's `edit_out` (`programs/sh/sh/sh.c:743`) is a plain `write(1, ...)`.
- The terminal widget (`sdk/ui/term/ui_term.c`, damage flushed after each write, `:1061`) can
  paint between two pty reads, so the blank line shows for a moment. Backspace is `KEY_BS` /
  `KEY_DEL` in `sh_edit_key`, which calls `redraw`.

## Steps
1. In `sh_edit_t` (`sh_edit.h`), add an output buffer (e.g. `char obuf[SH_LINE_MAX * 2 + 256]`,
   sized for prompt + line + escape sequences) and its length. `put()` and the direct
   `ed->out` calls append to it. When the buffer would overflow, flush it first, so output is
   never lost.
2. Flush (one `ed->out` call) at the end of `sh_edit_key` and of `sh_edit_begin`, and before
   any return from them. Flushing on every return path is the whole fix: check every `return`
   in `sh_edit_key`.
3. Nothing changes in `sh.c`: `edit_out` stays as it is.

## Tests
- Host, `programs/sh/sh/test/test_edit.c`: a counting `out` callback. Typing `abc` then
  Backspace gives exactly one `out` call for the Backspace, and its bytes equal the old output
  (same escape sequences). Also one call for Ctrl-U, Ctrl-L, an arrow-key sequence (one call per
  key byte that produces output; zero for the ESC and `[` of a sequence) and Enter.
- A line long enough to overflow the buffer still comes out whole and in order.
- The existing `test_edit.c` checks of the output text keep passing unchanged.
- Board: `BOARD_TEST_ARGS="sh term" make board-test` (after `make flash`). By hand: Andre types
  and erases in the terminal window (no flicker). Add this to `COVERAGE.md` "Checks by hand".

## Docs
None (behavior unchanged). Code map in `modules/apps/shell.md` unchanged.
