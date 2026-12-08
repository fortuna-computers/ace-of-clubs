# Plan: 9.2.14b Lua `ui`: custom widgets, drawing, images, demo

## Goal
Extend the `ui` Lua module of 9.2.14a (`programs/lualib/ui.so/`, read its Code map
in `.claude/modules/apps/ui.md` and the 9.2.14a commit message first) with:
widgets written in Lua (paint, mouse, keys), the drawing helpers, card images loaded
from a file or a string (uploaded again by themselves after kshell), the image
widget, and a Lua demo. Needs 9.2.14a. fd watches stay for 9.2.16.

## Decisions (Andre, 2026-12-08)
All of 9.2.14a's hold (objects with properties, the tree owns widgets, errors raise,
handler errors propagate, Lua-style indexes, strings for constants, `on<event>`).
1. **Custom widgets** are `parent:widget{x, y, w, h, focusable, on<msg>...}`: one
   handler per message; returning `true` means handled, anything else runs the
   default (`ui_default_proc`: keys, the wheel and context menus bubble to the
   parent).
2. **Only custom widgets take low-level handlers.** Built-in widgets keep their C
   procs and expose only their events (`onclick`...). The binding never wraps a
   C proc.
3. **Colors** in drawing calls are a palette index 0-15 or a theme role name
   (`'face'`, `'text'`, `'field'`, `'highlight'`... as `ui.color`).
4. **Images** are objects made by the module, which allocates the card slot,
   uploads, and keeps the bytes to upload again on `UI_LOST`.

## Steps
1. **`lui_custom.c`** (new; add to `lui.h`'s file list and the Code map). Kind
   `'widget'` for widgets the program defines (the same kind name 9.2.14a gives to
   library-made widgets; those have no proc of ours, so they take no handlers:
   setting one raises). Constructor `parent:widget{...}` →
   `ui_widget_new(parent, lui_custom_proc, x, y, w, h, 0)`. `focusable` sets
   `UI_FOCUSABLE`. The proc looks up the Lua handler for the message in the
   widget's user value and calls it through 9.2.14a's pcall path (a handler error
   is kept as the pending error; the proc then returns as if unhandled).
   Messages → handlers and arguments:
   - `UI_MSG_PAINT` → `onpaint(w, {x, y, w, h})` (the area to repaint). Always
     counts as handled.
   - `MOUSE_DOWN`/`UP`/`MOVE`, `WHEEL` → `onmousedown`/`onmouseup`/
     `onmousemove`/`onwheel(w, m)`, `m = {x, y, button = 'left'|'right'|'middle',
     buttons = {left=, right=, middle=}, mods = {shift=, ctrl=, alt=, super=},
     inside (up), double (down), wheel (+1 up, -1 down)}`.
   - `KEY_DOWN`/`KEY_UP`/`CHAR` → `onkeydown`/`onkeyup`/`onchar(w, k)`,
     `k = {hid, key = name or nil, char = UTF-8 string or nil, mods}`. Key names
     come from 9.2.14a's name ↔ HID table (`lui_menu.c`), lowercase (`'left'`,
     `'enter'`, `'f5'`, `'a'`).
   - `ENTER`, `LEAVE`, `FOCUS_IN`, `FOCUS_OUT`, `THEME` → `onenter`, `onleave`,
     `onfocusin`, `onfocusout`, `ontheme(w)`; `RESIZE` → `onresize(w, width,
     height)`; `ENABLE` → `onenable(w, bool)`.
   - Everything else (CREATE, DESTROY, SET_TEXT, FIT, TAB_STOP, CONTEXT, EDIT,
     MENU, DEFAULT_KEY) goes straight to `ui_default_proc`, so `text`,
     `oncontext`, `onmenu` and `ondestroy` work as on other widgets.
   Methods: `capture()`, `invalidate([x, y, w, h])` (9.2.14a's). Properties:
   `font_height` (r).
2. **Drawing methods** on every widget, valid only inside its `onpaint` (outside,
   the C call fails and the method raises): `draw_rect(x, y, w, h, color
   [, fill])`, `draw_line(x1, y1, x2, y2, color)`, `draw_circle(cx, cy, r, color
   [, fill])`, `draw_text(x, y, s, fg [, bg])` (`bg` nil: transparent),
   `draw_bevel(x, y, w, h [, sunken])`, `draw_focus(x, y, w, h)`,
   `clip(x, y, w, h)`, `draw_image(x, y, img)`, `text_width(s)`. Color argument:
   an integer 0-15 or a role name, anything else raises.
3. **Images** (`lui_image.c`, new). `ui.image{file = path}` or
   `ui.image{data = string}` → image object with `w`, `h`, `slot` (r) and
   `free()`. Reads the FVB header for the size (see `uidemo.c:449`, and the card's
   docs in `~/prj/fortuna-graphics-card`, for the format: `'F','B'`, version,
   width and height as 16-bit little-endian...); not an FVB raises. Allocates with
   `wm_image_alloc`, uploads with `wm_upload`, keeps the bytes. `__gc` and `free()`
   release the slot (`wm_image_free`). `free()` on an image that a live image
   widget shows raises. An image widget keeps its image referenced, so GC
   can't free a slot that is on screen.
   **Upload again on LOST:** every window gets `UI_LOST` in the same dispatch. The
   binding always installs its own `UI_LOST` callback on windows (and calls Lua
   `onlost` after it). On the first one it uploads every live image, then sets a
   flag that a 0 ms timer clears, so the other windows' LOST in the same burst
   don't upload again. Images are uploaded before the repaint that ends the
   dispatch.
4. **Image widget** kind `'image'`: `parent:image{x, y, w, h, image = img,
   frame = bool}`; `image` (rw; nil: empty, slot -1), `frame` (rw). Uses
   `ui_image_new`/`ui_image_set`/`ui_image_set_frame` with the image's slot and
   size.
5. **Host tests** (the harness of 9.2.14a, `programs/lualib/ui.so/test/`). The
   harness supplies `wm_image_alloc`/`wm_upload`/`wm_image_free` stubs that log
   (`alloc 3`, `upload 3 137`, `free 3`) to a list that Lua reads as
   `fake.images()`. New scripts:
   - `custom.lua`: a custom widget's `onpaint` drawing appears in the fake's batch
     lines (rect, line, circle, text, bevel, clip, image), with role colors
     resolved; mouse handlers get the fields (double click, mods, inside, wheel);
     a key handler returning nil lets the key bubble (a parent custom widget gets
     it), returning true stops it; `onchar` after an unhandled key down; drawing
     outside `onpaint` raises; a bad color raises; `focusable` and Tab.
   - `images.lua`: load from data (a small FVB built in the script) and from a
     file (written to a temp path by the script); a bad header raises; `w`/`h`;
     `fake.wm(LOST)` with two windows uploads once; GC of an unreferenced image
     frees its slot, but not while an image widget shows it; `free()` while shown
     raises.
6. **Board**: extend `programs/tests/uilua.lua` (`test/board/uilua.t`): a custom
   widget painted (batches accepted by the card, nothing refused), an image loaded
   from data and shown in an image widget. Update COVERAGE.md.
7. **Demo** `programs/tests/uidemo.lua`: a Lua version of the main ideas of
   `uidemo`, small: a window with a menu bar, a few standard widgets with
   handlers, a custom-drawn canvas (click to put dots, arrow keys move a cursor),
   an image, a message box from the menu. Add it to `programs/etc/start.menu`
   under Demos (`uidemo` is at line 19) as `/sys/lua /sys/tests/uidemo.lua`, if a
   menu entry can pass arguments. If it can't, leave it out of the menu and say
   so in the commit message's open questions. Andre tries it by hand: add it to
   STATUS "Ask Andre to try by hand" via the commit message.
8. **Docs** (same commit): `.claude/modules/apps/ui.md` Code map adds
   `lui_custom.c`, `lui_image.c`, the demo. Delete this plan file.

## Open (provisional, record in OPEN_QUESTIONS "Lua ui binding")
- `onpaint` always counts as handled; nothing is drawn by default under it.
- A handler error inside a proc makes the proc act as if the message was not
  handled (the error comes out of the loop).
- Key names are lowercase in key events, case-insensitive in menu key strings.
- `free()` of a shown image raises (rather than emptying its widgets).
- Images keep their file's bytes in memory (PSRAM) to upload again after kshell.
