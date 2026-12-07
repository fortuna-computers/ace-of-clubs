# Plan: task 9.2.1, widget library core

The first subtask of 9.2 (the widget library, `sdk/ui/`). It builds the
machinery every widget uses: windows, the widget tree, message procs,
callbacks, the main loop, drawing helpers, redraw, mouse and keyboard
routing, focus, and colors from the WM's theme. No real widget yet: each
widget (label, button, ...) is its own later subtask (9.2.2-9.2.12). Read
DECISIONS "Widget library (9.2)" and "Widget clipping (9.2.1)" first; the
WM client library is `sdk/wm/` (`wm_client.h`, `wm_proto.h`), the card's
command library is `sdk/fortuna_client/`.

## Needs (check before starting)

- **The graphics card's "set clip" command** (GUI mode, proposed opcode
  0x9A, `fc_set_clip(buf, max, x, y, w, h)`; requested with
  `.claude/prompts/card-clip.md`). Once the card project has it, update the
  vendored copy in `sdk/fortuna_client/` (copied unchanged, as always) and
  delete `.claude/prompts/card-clip.md`. If the card's final command
  differs from the proposal (opcode, reset rules), follow the card's docs
  (`~/prj/fortuna-graphics-card/doc/protocol.md`) and note it in the commit.
  If it isn't there yet: stop and tell Andre.
- **9.1.1 built** (theme in `[wm]` keys, `wm_theme.{h,c}`, `THEME_RELOAD`,
  `wm reload`; `.claude/plans/wm-menus.md`).
- 9.1.3 (`WM_WINDOW_FIXED`) is optional: if it is built, windows without
  `UI_RESIZABLE` are created fixed; if not, every window can be resized
  and the library just handles the resize.

## Decisions taken (Andre, 2026-12-07)

1. **Retained mode.** The program builds widgets once; the library keeps the
   tree, redraws what changed and calls the program's callbacks.
2. **Static library in `sdk/ui/`**, compiled into each program the same way
   `sdk/wm` is (not a shared `.so`, not in the kernel ABI).
3. **C API, easy to bind:** no varargs, plain types, every callback takes a
   `void *user`. A Lua binding is a later subtask (9.2.14).
4. **Typed functions and callbacks outside, message procs inside.** Each
   widget kind is a proc `int proc(ui_widget *, int msg, void *arg)`;
   custom widgets (terminal, editor) are procs too.
5. **Widgets are drawn by the library in the window's client part.** The
   card has no child windows; card popups are only for floating parts
   (later subtasks: drop-down, popup menu).
6. **Absolute positions, no layout engine.** Positions are relative to the
   parent. Resizable windows move their widgets themselves on `UI_RESIZED`.
7. **Colors from the theme, font fixed.** Widgets use the built-in font 0
   (7x14) unless the program sets another per widget; a theme font change
   affects only the WM. The **WM is the theme's only reader**: it reads
   `[wm]` and new `[ui]` keys; clients ask it for the color table
   (`THEME_GET`) and it broadcasts `THEME_CHANGED` after a reload.
8. **Main loop:** `ui_run()` is built from `ui_fd()` / `ui_dispatch()` /
   `ui_next_timeout()`, which programs may drive themselves; plus fd
   watches and timers.
9. **Widget tree:** windows are root widgets; every widget has a parent and
   is clipped to it; destroying a widget destroys its children; destroying
   is deferred until the current dispatch returns, so callbacks never see a
   freed widget. Closing the last window makes `ui_run` return.
10. **Each widget's drawing is clipped by the card** (set clip), at the pixel.
11. **Keyboard:** Tab order is creation order by default
    (`ui_widget_set_tab_index` changes it); Tab / Shift+Tab skip disabled,
    hidden and non-focusable widgets; focus shows as a dotted rectangle in a
    theme color. No mnemonics (Alt+letter) in 9.2: a reserved flag only.
12. **Mouse:** motion is on for every UI window (drags need it; the WM
    merges motion). No hover look in built-in widgets, but widgets get
    `ENTER`/`LEAVE` messages.
13. **Tests:** behavior on the host with a fake WM backend; the board tests
    what needs the real WM (no input injection); a `uidemo` program for
    Andre's manual checks.

## The C API (`sdk/ui/ui.h`)

Names below are the interface; Andre agreed to its shape. Small additions a
widget subtask needs are fine; renaming or changing what's here is his call.

```c
typedef struct ui_widget ui_widget;   // opaque; a window is a ui_widget too
typedef ui_widget ui_window;

/* --- the library and the loop --- */
int  ui_init(void);                   // connects to the WM (wm_connect), THEME_GET
void ui_exit(void);                   // destroys everything, disconnects
int  ui_run(void);                    // until ui_quit or no window is left; 0, or -1 + errno
void ui_quit(void);
int  ui_fd(void);                     // the fd to poll (the WM's .in queue)
int  ui_dispatch(void);               // handle what's waiting (no blocking), run due timers,
                                      // then flush redraws; 0, or -1 + errno
int  ui_next_timeout(void);           // ms until the next timer, -1 if none
typedef void (*ui_fd_cb)(int fd, short revents, void *user);
int  ui_watch_fd(int fd, short events, ui_fd_cb cb, void *user);   // id, or -1
int  ui_unwatch_fd(int id);
typedef void (*ui_timer_cb)(int id, void *user);
int  ui_timer(int ms, bool repeat, ui_timer_cb cb, void *user);    // id, or -1
int  ui_timer_cancel(int id);

/* --- windows --- */
#define UI_RESIZABLE 0x01             // otherwise fixed (WM_WINDOW_FIXED, when 9.1.3 exists)
ui_window *ui_window_new(const char *title, int w, int h, unsigned flags);  // client size
int  ui_window_set_title(ui_window *win, const char *title);
int  ui_window_set_menu(ui_window *win, const wm_menu_item *items, size_t n);  // UI_MENU events
int  ui_window_id(ui_window *win);    // the WM window id, for direct sdk/wm calls
int  ui_window_set_default(ui_window *win, ui_widget *w);  // gets DEFAULT_KEY on Enter; NULL: none
int  ui_window_set_cancel(ui_window *win, ui_widget *w);   // gets DEFAULT_KEY on Esc; NULL: none

/* --- widgets --- */
typedef int (*ui_proc)(ui_widget *w, int msg, void *arg);
ui_widget *ui_widget_new(ui_widget *parent, ui_proc proc,
                         int x, int y, int w, int h, size_t data_size);
void *ui_widget_data(ui_widget *w);   // the proc's private block, zeroed at creation
int   ui_default_proc(ui_widget *w, int msg, void *arg);
int   ui_widget_destroy(ui_widget *w);            // deferred; children too
int   ui_widget_move(ui_widget *w, int x, int y, int width, int height);
void  ui_widget_rect(ui_widget *w, int *x, int *y, int *width, int *height);
ui_widget *ui_widget_parent(ui_widget *w);
ui_window *ui_widget_window(ui_widget *w);
int   ui_widget_enable(ui_widget *w, bool on);    // children inherit "disabled" when drawn and hit
int   ui_widget_show(ui_widget *w, bool on);
bool  ui_widget_enabled(ui_widget *w);            // itself and every parent
bool  ui_widget_visible(ui_widget *w);
#define UI_FOCUSABLE 0x01
#define UI_MNEMONIC  0x02             // reserved, unused in 9.2
int   ui_widget_set_flags(ui_widget *w, unsigned flags);
int   ui_widget_set_tab_index(ui_widget *w, int n);
int   ui_widget_focus(ui_widget *w);
bool  ui_widget_has_focus(ui_widget *w);          // focused in its window, and the window has the keyboard
int   ui_widget_set_font(ui_widget *w, int slot); // default 0
void  ui_widget_invalidate(ui_widget *w);         // redraw at the next flush
int   ui_widget_capture(ui_widget *w);            // mouse to w until every button is up (automatic on press)
void  ui_widget_set_user(ui_widget *w, void *user);
void *ui_widget_user(ui_widget *w);

/* --- program callbacks --- */
typedef void (*ui_cb)(ui_widget *w, int event, void *arg, void *user);
int  ui_on(ui_widget *w, int event, ui_cb cb, void *user);   // one per (widget, event); NULL removes
int  ui_emit(ui_widget *w, int event, void *arg);            // for procs: call it if set

/* --- drawing, for procs, during UI_MSG_PAINT only --- */
int ui_draw_rect(ui_widget *w, int x, int y, int width, int height, int color, bool fill);
int ui_draw_line(ui_widget *w, int x1, int y1, int x2, int y2, int color);
int ui_draw_text(ui_widget *w, int x, int y, const char *utf8, int fg, int bg);  // bg -1: transparent
int ui_draw_bevel(ui_widget *w, int x, int y, int width, int height, bool sunken);
int ui_draw_focus(ui_widget *w, int x, int y, int width, int height);  // dotted
int ui_draw_image(ui_widget *w, int x, int y, int slot);
int ui_text_width(ui_widget *w, const char *utf8);  // pixels in w's font (fixed width: chars * cell)
int ui_font_height(ui_widget *w);

/* --- theme --- */
int ui_color(int role);               // UI_COLOR_* -> palette index 0-15
```

Events for `ui_on` (core ones; widgets add their own, e.g. `UI_CLICKED`):
`UI_CLOSE` (window: close box; no callback = destroy the window),
`UI_RESIZED` (window: new client size in a `ui_size` arg), `UI_MENU`
(window: arg is the item id), `UI_FOCUS` (window got/lost the keyboard),
`UI_LOST` (window: card images and fonts are gone after kshell; programs
re-upload theirs; the library redraws everything anyway). Event numbers are
an enum in `ui.h`, with widget events above `UI_EVENT_WIDGET` (= 100).

Messages to procs (enum `UI_MSG_*`; each arg is a struct in `ui.h`):
`CREATE`, `DESTROY`, `PAINT` (`ui_paint`: the dirty rectangle, widget
coordinates), `MOUSE_DOWN`, `MOUSE_UP` (`ui_mouse`: x, y in widget
coordinates, button, modifiers, `inside` for UP), `MOUSE_MOVE`
(`ui_mouse`: buttons held), `WHEEL` (`ui_mouse`: +1 up / -1 down),
`ENTER`, `LEAVE`, `KEY_DOWN`, `KEY_UP` (`ui_key`: HID code, modifiers),
`CHAR` (`ui_key`: the Unicode code point and its UTF-8), `FOCUS_IN`,
`FOCUS_OUT`, `RESIZE` (after `ui_widget_move` changed the size), `ENABLE`
(enabled or disabled, itself or through a parent), `THEME` (colors
changed), `DEFAULT_KEY` (see "Keyboard"). A proc returns 1 if it handled
the message, 0 if not; it passes what it doesn't handle to
`ui_default_proc`.

Errors: constructors return NULL and set errno; other calls return -1 and
set errno. Bad arguments (NULL, a widget already destroyed, drawing outside
`PAINT`) are logged on stderr naming the function and what was wrong
(`ui: ui_widget_move: widget is being destroyed`) and give `EINVAL`. Out of
memory: `ENOMEM`, logged. Nothing fails silently; nothing aborts.

## WM side (`programs/wm/`, `sdk/wm/`)

Protocol: the next `WM_PROTO_VERSION` after whatever 9.1.x left (check
`sdk/wm/wm_proto.h`; 9.1.3's plan takes 0x16 and 0x99). New messages:

| Direction | Type | Message | Fields |
|---|---|---|---|
| to WM | 0x33 | THEME_GET | (none) |
| to client | 0x9A | THEME | count (u8), then `count` colors (u8 each), indexed by role |
| to client | 0x9B | THEME_CHANGED | (none) |

- Roles are an enum in `wm_proto.h` (`WM_COLOR_*`), a table the WM fills
  and clients index (the library's `UI_COLOR_*` are the same numbers). A
  client that knows more roles than `count` uses its own defaults for the
  rest, so new roles don't break old programs.
- THEME_CHANGED goes to every client after a THEME_RELOAD (after the WM has
  redrawn its own parts). It is not merged or dropped like motion; a client
  whose `.in` is full is handled as today (hung).
- Library (`sdk/wm`): `int wm_theme_get(uint8_t *colors, int max)` (count,
  or -1; a round trip like LIST) and `WM_EV_THEME_CHANGED`.
- `wm_theme.{h,c}`: the `[ui]` keys below join the theme struct, read and
  validated like the `[wm]` ones (bad value: logged, default used). Defaults
  with one-line comments in `programs/etc/system.conf`, in a new `[ui]`
  section.

Roles and where each comes from (reuse a `[wm]` key where the meaning is
the same; the rest are `[ui]` keys):

| Role | Key | Default | What |
|---|---|---|---|
| FACE | `ui.face` | 15 | window background, button faces |
| TEXT | `ui.text` | 0 | text on FACE |
| TEXT_DISABLED | `wm.menu_disabled` | (5) | disabled text |
| EDGE | `wm.edge` | (0) | outlines |
| BEVEL_LIGHT | `wm.bevel` | (5) | the light side of a bevel (`none`: FACE) |
| BEVEL_DARK | `ui.bevel_dark` | 0 | the dark side of a bevel |
| FIELD | `ui.field` | 15 | text field and list background |
| FIELD_TEXT | `ui.field_text` | 0 | their text |
| HIGHLIGHT | `wm.highlight` | (3) | selection |
| HIGHLIGHT_TEXT | `wm.highlight_text` | (15) | selected text |
| FOCUS | `ui.focus` | 0 | the focus rectangle |

The defaults should match the card demo look of 9.1.1's frames; adjust
them if they look wrong next to the frames on screen and say so in the
commit.

## How the library works (`sdk/ui/`)

Files (each one job; host-tested unless marked):
- `ui.h`: the API above.
- `ui_backend.h`, `ui_backend_wm.c` (board only): the library's only
  contact with the WM, a narrow interface: connect, create/destroy/
  configure/title/menu a window, send a draw batch for a window, get the
  theme, next event (non-blocking), the fd. The real one calls `sdk/wm`;
  host tests use a fake (`test/fake_backend.c`).
- `ui_widget.c`: the tree (children in creation order; later ones on top),
  create/destroy (deferred: marked, then freed after the dispatch returns,
  children first, `DESTROY` sent before freeing), move, enable, show,
  flags, user data, callbacks (`ui_on`/`ui_emit`).
- `ui_window.c`: windows on the WM, close/resize/menu/focus/lost events.
- `ui_input.c`: mouse and keyboard routing, focus and Tab order.
- `ui_paint.c`: dirty tracking, the flush, and the `ui_draw_*` helpers.
- `ui_loop.c`: `ui_run`, `ui_dispatch`, fd watches, timers (monotonic
  clock; due timers run in order of due time).
- `ui_theme.c`: the color table, `THEME_CHANGED`.

**Redraw.** `ui_widget_invalidate` (and Exposes, moves, enable/show
changes, theme changes) mark rectangles dirty per window, merged into the
bounding rectangle per widget (simple first; measure before doing better).
At the end of each `ui_dispatch`, the flush paints, per window, every
visible widget that touches a dirty area, parents before children (painter's
order), each with a `set clip` to the widget's rectangle cut by its
parents', then `PAINT`. Everything for one window goes out as **one
`wm_draw` batch** (the WM puts its own set target in front, which resets
the clip, so no clip leaks out of the batch). The window's root widget
paints FACE. Drawing calls outside `PAINT` are refused (`EINVAL`, logged).

**Mouse.** The card's events come in client coordinates. A press hit-tests
the window's tree (topmost visible child first, recursing; disabled widgets
take the hit but get no message) and captures the mouse for that widget
until every button is up; `MOUSE_MOVE` and `MOUSE_UP` go to it, with
`inside` on the release. Without capture, motion tracks the widget under
the pointer and sends `LEAVE`/`ENTER` when it changes (also `LEAVE` when
the pointer leaves the window; the card gives no leave event, so this is
"the next motion elsewhere"). The wheel goes to the widget under the
pointer and bubbles to its parents until one handles it. A press on a
focusable widget focuses it.

**Keyboard.** Keys go to the window's focused widget (or the window). A
`KEY_DOWN` or `CHAR` the widget doesn't handle bubbles to its parents and
then the window, whose default proc does: Tab / Shift+Tab (next / previous
focusable, enabled, visible widget in tab order, wrapping), and Enter / Esc
(sent as `DEFAULT_KEY` to the widgets set with
`ui_window_set_default(win, w)` / `ui_window_set_cancel(win, w)`; the
button subtask is their first user; with none set, nothing happens). The
first focusable widget gets the focus when the window is created or when
the focused one is hidden, disabled or destroyed. Focus changes send
`FOCUS_OUT` then `FOCUS_IN` and invalidate both.

**Theme.** `ui_init` gets the table (THEME_GET); `UI_COLOR_*` past the
WM's count use built-in defaults (the table above). On THEME_CHANGED: get
it again, send `THEME` to every widget, invalidate every window.

**Lost.** On WM's LOST (kshell ran): emit `UI_LOST` on each window, then
invalidate everything; the WM sends the Exposes anyway.

## Example (goes into `ui.h`'s top comment, and `uidemo` shows it)

A custom widget: a box that counts clicks.

```c
typedef struct { int clicks; } counter;

static int counter_proc(ui_widget *w, int msg, void *arg) {
    counter *c = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT: {
        char s[16]; int x, y, cw, ch;
        ui_widget_rect(w, &x, &y, &cw, &ch);
        snprintf(s, sizeof s, "%d", c->clicks);
        ui_draw_bevel(w, 0, 0, cw, ch, false);
        ui_draw_text(w, 4, 4, s, ui_color(UI_COLOR_TEXT), -1);
        return 1; }
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->inside) { c->clicks++; ui_widget_invalidate(w); }
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}
```

## Programs

- `programs/tests/uitest` (board): modes run by `ui.t`. Checks against the
  real WM: `ui_init`; windows created, retitled, menus set, destroyed;
  widgets created and drawn (a flush followed by `wm_sync` returns without
  a WM error); `wm list` shows the windows; THEME_GET returns the table and
  it matches `[ui]`/`[wm]` values; after `config set ui.face 7` and `wm
  reload`, a THEME_CHANGED arrives and `ui_color(UI_COLOR_FACE)` is 7 (put
  the old value back); timers fire in order and on time (± a tick);
  `ui_watch_fd` on a pipe fires; a killed uitest leaves no window in `wm
  list`; `ui_run` returns when the last window is destroyed. Prints
  `uitest: N passed, 0 failed` like the other test programs.
- `programs/tests/uidemo`: one window that will hold one of each built-in
  widget; in 9.2.1 it shows a few `counter` widgets from the example (one
  disabled, one in a smaller child to show clipping) and Tab moving the
  focus. Each widget subtask adds its widget. For Andre's manual checks with
  the real mouse and keyboard.

## Tests

Host (`sdk/ui/test/`, run by `make test`; the fake backend records draw
batches decoded to readable lines, e.g. `clip 10,10 40x20`, `rect 0,0
40x20 c15 fill`, `text 4,4 f0 c0 "3"`, and lets a test inject events):
- Tree: create, children in order, `ui_widget_parent`/`window`; destroy a
  parent destroys children (DESTROY to each, children first); destroy
  inside a callback is deferred (the widget is still valid until the
  dispatch returns, then freed; calls on it meanwhile give EINVAL, logged);
  destroying the last window ends `ui_run`.
- Callbacks: `ui_on` sets, replaces, NULL removes; `ui_emit` with none set
  does nothing; `user` passed through.
- Paint: invalidate one widget repaints it and its children, not siblings;
  one batch per window per flush; each widget's batch starts with its clip;
  a child clipped to its parent (clip is the intersection); a child wholly
  outside its parent isn't painted; hidden widgets aren't painted; an
  Expose repaints only widgets it touches; nothing dirty, nothing sent;
  drawing outside PAINT is refused.
- Mouse: press hits the topmost widget; press then move outside then
  release: MOVE and UP go to the pressed widget, `inside` false; ENTER/LEAVE
  when moving between siblings; disabled widget gets no message; wheel
  bubbles to the first parent that handles it; press focuses a focusable
  widget.
- Keyboard: keys go to the focused widget; unhandled keys bubble; Tab and
  Shift+Tab cycle in tab order, skipping disabled, hidden and non-focusable
  widgets, wrapping; `ui_widget_set_tab_index` changes the order; a window
  with no focusable widget: Tab does nothing; hiding/disabling/destroying
  the focused widget moves the focus to the next; Enter/Esc reach the
  default/cancel widget as `DEFAULT_KEY`, and do nothing when none is set;
  `ui_widget_has_focus` false while the window doesn't have the keyboard.
- Window events: close box with and without `UI_CLOSE` callback;
  `UI_RESIZED` with the new size; `UI_MENU` with the item id; LOST emits
  `UI_LOST` and repaints everything.
- Theme: the table from THEME_GET; a shorter table falls back to defaults
  for the missing roles; THEME_CHANGED sends `THEME` to every widget and
  repaints.
- Loop: `ui_next_timeout` with no timers is -1; timers in due order; a
  repeating timer re-arms; cancel inside its own callback; watch/unwatch an
  fd; `ui_quit` from a callback returns from `ui_run`.
- Errors: NULL and destroyed widgets give EINVAL with a stderr line naming
  the function.

WM host tests (`programs/wm/test/`): the `[ui]` keys (defaults, good and
bad values); the THEME table filled from `[wm]` and `[ui]`.

Board (`test/board/ui.t`, `% needs card`, like `wm.t`): runs `uitest`
(it starts `/sys/wm` itself, as `wmtest` does) and checks the summary line,
then that sh's screen is back. Add `uitest` and `uidemo` to `boot.t`'s
`/sys/tests` listing.

## Steps

1. Vendor the card's new `fc_set_clip` (see "Needs").
2. WM: `[ui]` keys in `wm_theme`, THEME_GET/THEME/THEME_CHANGED, the
   protocol version, `wm_theme_get` and the event in `sdk/wm`; host tests.
3. `sdk/ui/`: backend interface and fake, tree and callbacks, loop and
   timers, paint and clip, input and focus, theme; host tests with each.
4. The real backend (`ui_backend_wm.c`); build `sdk/ui` into programs the
   way `sdk/wm` is (`kernel/main/rom.cmake`, `sdk/ace.mk`/CMake for
   outside programs).
5. `uitest`, `ui.t`, `uidemo`, `boot.t`'s listing.
6. Docs: a new module file `.claude/modules/apps/ui.md` (the library's
   design: files, redraw, routing, theme) and the index in
   `.claude/design.md`; COVERAGE.md for `ui.t`; the theme keys in
   `programs/etc/system.conf`. `doc/` only when Andre asks (the header and
   `uidemo` are the reference meanwhile).

## Open (record in OPEN_QUESTIONS if still open after building)

- Default `[ui]` colors: chosen to match 9.1.1's look; Andre checks them on
  screen.
- Dirty areas are one bounding rectangle per widget: fine until measured
  otherwise (a list repainting a whole column for one row is the likely
  first pain; the list subtask may add row-level invalidation).
- Scrolling in GUI mode: the card drops 0x2E there; asked about in the clip
  prompt. Until it exists, scrolled widgets repaint their visible area.
- Leave detection uses the next motion elsewhere (the card has no leave
  event): a pointer that jumps out of the window leaves the last widget
  "entered" until it returns. Fine for no-hover widgets.
