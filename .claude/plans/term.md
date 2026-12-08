# Plan: 9.3a GUI terminal: the terminal widget and the `term` program

## Goal
A terminal in a window: `term` opens a resizable window holding a terminal widget,
runs `sh` (or a given command) on a pseudo-terminal, and shows it with libvterm.
Typing, colors, cursor, resize, title and exit work. Scrollback, selection,
copy/paste and mouse reporting are 9.3b (`plans/term-select.md`), built on this.

**Needs** 15.1/15.2 (`plans/vterm.md`: `sdk/vterm/`, `ACE_VTERM`) and 15.3
(`plans/pty.md`: `openpty`, `TIOCSWINSZ`, hang-up) built first. Check both are in
`git log` before starting; if not, stop and say so.

## Reference implementation
The graphics card's own terminal mode is libvterm-based and solves the same
problems on the card side: `~/prj/fortuna-graphics-card/src/terminal/`
(`terminal.c` drawing and libvterm callbacks, `colors.c` palette mapping,
`keys.c` HID -> libvterm keys, `cell.c`, `selection.c` for 9.3b) and its doc
`doc/modules/terminal.md`. Same author and license (AGPL-3.0, as this repo):
adapting its code is fine; say so in the file's header comment ("adapted from
fortuna-graphics-card src/terminal/X.c"). Match its behavior unless this plan
says otherwise.

## Decisions (Andre, 2026-12-08)
1. **A terminal widget in the widget library**, a custom widget proc, so 9.5
   (IDE console), 8.12 (SSH in a window) and others reuse it; `programs/term/`
   only glues it to a pty. It lives apart from the `ui_*.c` glob so programs
   that don't use it don't compile libvterm: header `sdk/ui/ui_term.h`,
   sources `sdk/ui/term/*.c`, SDK variable `ACE_UI_TERM` (= those sources +
   `ACE_VTERM` + `ACE_UI`) in `sdk/ace.mk` and `sdk/ace-program.cmake`.
2. **Size and font**: opens at 80x25 cells, window `UI_RESIZABLE`; on resize
   the widget recomputes rows/cols (whole cells; the leftover strip is
   painted in the background color), resizes libvterm, and reports the new
   size (the program sends `TIOCSWINSZ`). Font: built-in slot from
   `[term] font` (default 0, 7x14). `term -g ROWSxCOLS` overrides the size.
   A GUI setting for font and colors comes with 9.4's settings app (it edits
   the same `[term]` keys).
3. **Colors as the card's terminal**: ANSI 0-15 straight onto the card's
   16-color palette (bold as bright), 256-color and RGB converted with
   libvterm then mapped to the nearest card color (the card's `colors.c`).
   Default fg/bg from `[term] fg` / `[term] bg` (card color numbers; default
   as the card's terminal: white on black). Not from the UI theme. Cursor as
   the card's: green block, blinking every 500 ms, restarted by a key; the
   program may change its shape (block/underline/bar) through libvterm.
   Attributes as the card: inverse, underline, bold (bright), strikethrough,
   blink with the cursor's timer; italic drawn normally; concealed ignored.
   Wide characters: two cells, the font's replacement character.
4. **Title and exit**: title "Terminal", or what the program sets with OSC 0/2.
   When the child exits (master read `EIO`, then `waitpid`) the window closes
   and `term` exits with the child's status. Closing the window (x, Quit)
   closes the master, so the pty hangs up (15.3: the foreground job gets
   SIGHUP, `sh` reads end of file); `term` then waits for the child up to
   2 s and kills it (SIGHUP) if it is still there.
5. **Start menu**: an entry `Terminal = /sys/term` in `programs/etc/start.menu`.
   `term [-g RxC] [command [args...]]`: without a command, `/sys/sh`.
6. `TERM=xterm-16color` in the child's environment (as the card's terminal).

## The widget API (`sdk/ui/ui_term.h`)
Keep it this small; it is the interface 9.5 and 8.12 will use.
```c
// A terminal: rows x cols cells in w's font (0: 25 x 80).
ui_widget *ui_term_new(ui_widget *parent, int x, int y, int rows, int cols);
// Feed bytes from the program (escape sequences and text).
int ui_term_write(ui_widget *t, const void *bytes, size_t len);
// Rows and columns now (they change when the widget is resized).
void ui_term_size(ui_widget *t, int *rows, int *cols);
// Pixel size of rows x cols cells in t's font (to size a window).
ui_size ui_term_pixels(ui_widget *t, int rows, int cols);
```
Events (`ui_on`), new values in `ui.h`'s event enum (append; existing values
unchanged):
- `UI_TERM_INPUT`: bytes to send to the program (keys, replies such as DA/DSR,
  later pastes and mouse reports). Arg: `ui_term_data { const char *bytes;
  size_t len; }`.
- `UI_TERM_RESIZED`: rows/cols changed (arg `ui_term_data` unused; read
  `ui_term_size`). Also sent once after creation.
- `UI_TERM_TITLE`: the program set a title (arg: the UTF-8 text).
- `UI_TERM_BELL`: BEL; the widget flashes itself (inverted for ~100 ms, the
  card's visual bell); the event is for programs that want more.
The widget takes Tab, Enter, Esc and Shift+F10 itself (no bubbling to the
window's default/cancel or context menu): a terminal needs every key.
Widget flag: focusable; it grabs focus on a click.

## Steps
1. `sdk/ui/term/ui_term.c`: the proc. `UI_MSG_CREATE`: `vterm_new`, UTF-8 on,
   screen layer with callbacks (`damage`, `movecursor`, `settermprop` for
   title/cursor shape/visibility/blink, `bell`, `resize`), alt screen on,
   `vterm_output_set_callback` -> emits `UI_TERM_INPUT`. `ui_term_write` ->
   `vterm_input_write`, then invalidate the damaged pixel rectangles
   (`ui_widget_invalidate_rect`); `UI_MSG_PAINT` draws the damaged cells as
   runs of same-pen cells with one `ui_draw_text` each (fg, bg), then
   underline/strike lines and the cursor. `UI_MSG_DESTROY`: `vterm_free`.
   Scrolling: no card scroll in windows, so `moverect` is not set and libvterm
   reports plain damage (whole rows redrawn); measure a full-screen scroll and
   note the time in the commit message.
2. `sdk/ui/term/ui_term_colors.c`: the card's palette mapping (adapted).
3. `sdk/ui/term/ui_term_keys.c`: `ui_key` (HID, mods, UTF-8) -> libvterm:
   `vterm_keyboard_unichar` for characters (Ctrl+letter as the control code,
   Alt as ESC prefix: libvterm's `VTERM_MOD_*`), `vterm_keyboard_key` for
   arrows, Home/End, PgUp/PgDn, Ins/Del, F1-F12, Enter, Tab, Backspace (DEL,
   0x7f), Esc; keypad as the card. Pure table code, adapted from `keys.c`.
4. Cursor blink and text blink: one `ui_timer` of 500 ms, only while the
   widget is visible and focused (unfocused: hollow block, no blink).
5. Build glue: `ACE_UI_TERM` in both SDK recipes and `rom.cmake`
   (`make test-sdk` checks they agree); `sdk/README.md` "Terminal widget".
6. `programs/term/term.c`: parse `-g`, read `[term]` keys (`ace_config_get`),
   `ui_init`, window (`UI_RESIZABLE`, client size from `ui_term_pixels`),
   `ui_term_new` filling it; `openpty` with the size; `posix_spawn` the
   command (`/sys/sh` default) with the slave as 0/1/2 in a new process group,
   `TERM` set; close the slave; `ui_watch_fd(master, POLLIN)` -> read up to
   4 KB -> `ui_term_write`; `UI_TERM_INPUT` -> `write(master)` (all of it;
   a short write retries); window `UI_RESIZED` -> resize the widget;
   `UI_TERM_RESIZED` -> `TIOCSWINSZ`; `UI_TERM_TITLE` -> `ui_window_set_title`;
   master `EIO` / `POLLHUP` -> `waitpid`, exit. Window close -> decision 4.
   Menus: File (New Terminal: spawns another `/sys/term`; Close), nothing else
   yet (Edit comes with 9.3b). Config keys `[term] font`, `fg`, `bg` with
   defaults and comments in `programs/etc/system.conf` (as `[wm]`'s).
7. `programs/etc/start.menu`: the Terminal entry.
8. Module docs: `.claude/modules/apps/ui.md` Code map (the `term/` files,
   `ui_term.h`); `.claude/modules/apps/gui.md` (term as an app); `doc/wm.md`
   only if it lists Start menu entries. Annotate 9.3a in `.claude/TASKS.md`;
   delete this plan in the same commit.

## Tests
- **Host (`make test`)**, `sdk/ui/test/test_ui_term.c` over the fake backend
  (built with `ACE_VTERM`'s sources; add it outside the `ui_*` loop):
  - write `hi` -> a paint draws text `hi` at cell (0,0) in default colors;
    `ESC[31m` -> fg is the card's red; `ESC[1;34m` -> bright blue; `ESC[38;5;196m`
    and `ESC[38;2;255;0;0m` -> the card's nearest red.
  - only damaged cells are repainted (a second write of one char paints one run).
  - keys: `a` -> INPUT `a`; Ctrl+C -> `\x03`; Up -> `ESC[A` (and `ESCOA` after
    `ESC[?1h`); F1 -> `ESCOP`; Alt+x -> `ESC x`; Enter -> `\r`;
    Backspace -> `\x7f`; Tab and Esc go to INPUT, not to the window.
  - `ESC[6n` -> INPUT carries the cursor report.
  - OSC `ESC]0;hello\a` -> `UI_TERM_TITLE` "hello"; BEL -> `UI_TERM_BELL`.
  - resize the widget to fit 10x40 -> `UI_TERM_RESIZED`, `ui_term_size` 10,40;
    text at the top left survives.
  - `ui_term_pixels(t, 25, 80)` with the 7x14 font -> 560 x 350.
  - colors mapping table: the 16 ANSI colors, default fg/bg from settings.
- **Board**: `test/board/term.t` (`% needs card`): start `/sys/wm` as
  `ui.t` does, run `term -g 10x40 /sys/tests/hello` -> the window appears and
  closes by itself, `term` exits 0, nothing refused by the card (the WM log
  shows no errors), no process left (`ps`). If the battery can type into a
  GUI window (check `wm.t`/`wmtest`), also: `term` with `sh`, close it, and
  `ps` shows no `sh` left (hang-up). Otherwise leave that to the by-hand list.
- **By hand (add to STATUS's list for Andre)**: `term` from the Start menu;
  `ls` colors, `vi` (arrows, Esc, resize while open), `top`-like programs,
  Ctrl+C on `count`, resize the window, close with a job running, `telnet`
  to telehack (16 colors), several terminals at once.

## Left open
- WM shortcuts (F10, Alt+Tab, Ctrl+Alt+W) never reach the terminal's
  programs (e.g. `mc` wants F10): fine for now (OPEN_QUESTIONS).
- Scrolling speed without a card window-scroll command: if slow, a card task
  ("scroll a window part's rectangle") is the fix.
- Audible bell (11.x, audio).
