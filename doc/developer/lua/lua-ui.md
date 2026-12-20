# The `ui` module

`/sys/lualib/ui.so` is the [widget library](../gui/ui.md) for Lua: windows, the
built-in widgets, events, timers, fd watches, menus, dialogs and the clipboard.
It needs the window manager (`/sys/wm/wm`) to be running.

Teal: `/sys/lualib/ui.d.tl` declares this module (see [`tl`](../../user/apps/posix/tl.md)).

```lua fragment
local ui = require "ui"

local win = ui.window{title = "Hello", w = 200, h = 80}
win:button{x = 10, y = 10, w = 80, h = 24, text = "Quit",
           onclick = function() win:destroy() end}
ui.run()   -- returns when the last window is gone
```

To have File Manager run a script without opening a terminal next to it, give the script a line
`-- ace: gui` among its first 512 bytes (and the execute bit).

## Objects

Widgets are objects. State is read and written as fields (`lbl.text = "x"`),
actions are methods (`w:destroy()`). A parent builds its children with one table,
where any property or handler may be given:
`win:button{x=10, y=40, w=80, h=24, text="OK", onclick=fn}`.

- A widget lives until `w:destroy()`, or until its parent or window goes (a
  window's close box with no `onclose`, a dialog that ended, `ui.exit()`), whatever
  Lua still holds. After that `w.alive` is false, `w.kind` still works and anything
  else raises `ui: widget destroyed`.
- Errors raise: bad arguments, dead widgets, unknown properties
  (`ui: no property 'colour' in button`) and failed calls
  (`ui.window: no window manager (No such file or directory)`). An aborted dialog
  is a result, not an error.
- Handlers are named `on<event>` and get the widget first. A handler that raises
  stops the loop: `ui.run()`, `ui.dispatch()` or the blocking box re-raises the
  error with its traceback.
- Rows of lists count from 1. Text selections are byte positions `(i, j)`, 1-based
  and inclusive like `string.sub`; an empty selection at `i` is `(i, i-1)`.

## Module functions

| Function | |
|---|---|
| `ui.window{title, w, h, resizable}` | a window; `w` and `h` are required |
| `ui.init()`, `ui.exit()` | connect (the first call that needs the WM does it), destroy everything |
| `ui.run()`, `ui.quit()` | the loop until the last window is gone, or `quit` |
| `ui.dispatch()`, `ui.fd()`, `ui.next_timeout()` | your own loop: `fd` and the timeout are `nil` when there is none |
| `ui.timer(ms, fn [, repeat])` | a timer object with `:cancel()` and `:active()`; `fn(timer)` |
| `ui.watch(target, events, fn)` | call `fn` when an fd is ready, see [Watching fds](#watching-fds) |
| `ui.clipboard()`, `ui.set_clipboard(s)` | the WM's clipboard as text |
| `ui.color(role)` | the palette index of `"face"`, `"text"`, `"text_disabled"`, `"edge"`, `"bevel_light"`, `"bevel_dark"`, `"field"`, `"field_text"`, `"highlight"`, `"highlight_text"` or `"focus"` |
| `ui.dialog{owner, title, w, h, resizable, ondone}` | a modal window, see below |
| `ui.message_box{...}`, `ui.input_box{...}` | see below |

## Watching fds

`ui.watch(target, events, fn)` makes the loop (`ui.run`, `ui.dispatch` and the
loops of blocking dialogs and boxes) also wait on one of your own fds, so the
windows keep working while a socket, pipe or message queue has nothing to say.
It returns a watch object, and the loop calls `fn(watch, ev)` when the fd is
ready.

- `target`: an fd number, a `posix.fd` (through its `fileno`), or anything with
  a `getfd` method (LuaSocket sockets, `ssl` connections). The fd is read once,
  here. A `getfd` that returns -1 (a closed socket) raises.
- `events`: `"r"` (readable), `"w"` (writable) or `"rw"`. `ev` has the letters
  that happened, in the order `r w h e`: `h` is a hang-up (the other end
  closed), `e` an error. For example `"r"`, `"rh"`, `"h"`.
- Fields: `target` (read-only), `events` (can be set: `"w"` while a
  non-blocking connect finishes, then `"r"`), `active` (read-only, false once
  the watch has ended). `watch:cancel()` ends it, and does nothing on a watch
  that already ended.
- A watch lives until `cancel()`, until it ends itself or until `ui.exit()`,
  whether Lua still holds it or not, and it keeps its target from being
  collected.
- An event with `h` or `e` but no `r` ends the watch after `fn` returns. With
  `"rh"` the watch stays, so the last data can be read. A TCP socket whose peer
  closed only says `"r"`, and `receive` then returns `nil, "closed"`: cancel the
  watch there.
- Data that LuaSocket has already read into its own buffer leaves the fd "not
  readable". The loop checks for it: after any handler returns, a watch asking
  `"r"` whose target's `dirty()` is true is called again with `"r"`. So reading
  one line per call gets every line.
- Closing an fd that is still watched is an error: the loop raises
  `ui.watch: fd N was closed while watched (cancel the watch first)`.
- An error in `fn` stops the loop like any handler error.

```lua fragment
local socket = require "socket"
local conn = assert(socket.connect("127.0.0.1", 7000))
conn:settimeout(0)
ui.watch(conn, "r", function(w, ev)
  local line, err = conn:receive("*l")
  if line then log.text = log.text .. line .. "\n"
  elseif err == "closed" then w:cancel(); conn:close() end
end)
```

## Properties and methods of every widget

Properties: `x`, `y`, `w`, `h`, `text`, `enabled`, `visible` (reads give the
effective value), `focused` (writing `true` focuses), `font` (0-4, or the path of an `.fvf` font file), `tab_index`,
`focusable`, `data` (any Lua value), and read-only `parent`, `window`, `kind`,
`alive`.

Methods: `destroy()`, `focus()`, `move(x, y, w, h)`, `invalidate([x, y, w, h])`,
`edit("cut"|"copy"|"paste"|"select_all")`, `popup_menu(x, y, items)`,
`selected_radio()`. Handlers: `oncontext(w, {x, y, keyboard})`, `onmenu(w, id)`,
`onmenuclosed(w)`, `ondestroy(w)`.

`window`, `group` and `dialog` also build children: `label`, `button`, `check`,
`radio`, `field`, `area`, `scroll`, `list`, `dropdown`, `group`, `progress`.

## Kinds

| Kind | Properties (c: creation only) | Methods | Handlers |
|---|---|---|---|
| window | `title`, `resizable` (c), `menu`, `default`, `cancel`, `focused_widget`, `id` | | `onclose`, `onresize(w, width, height)`, `onfocus(w, bool)`, `onlost` |
| label | `align` (`"left"`, `"center"`, `"right"`) | | |
| button | | | `onclick` |
| check | `checked` | | `onchange` |
| radio | `selected` (only `true`) | | `onchange` |
| field | `password`, `max_length` | `select(i, j)`, `selection()` | `onchange`, `onactivate` |
| area | `nowrap` (c), `readonly`, `max_length` | `append(s)`, `select`, `selection` | `onchange`, `onactivate` |
| scroll | `vertical` (c), `min`, `max`, `page`, `value`, `step` | | `onchange` |
| list | `multi` (c), `count`, `current`, `selected`, `items` | `add`, `insert`, `remove`, `clear`, `text`, `value`, `set_text`, `set_value`, `is_selected`, `select`, `select_none`, `show` | `onchange`, `onactivate` |
| dropdown | the list's, and `rows`, `open` | the list's, except `show` | `onchange` |
| group | `text` is the caption | | |
| progress | `min`, `max`, `value`, `show_text`, `busy` | | |

A list's `items` is an array of strings or `{text, value}` pairs; a row's value
is any Lua value (`list:value(row)`). `list.selected` is the first selected row
or `nil`; setting it to `nil` selects none. A list's `text(row)` is a method.

## Custom widgets

`parent:widget{x, y, w, h, focusable, on<message>...}` makes a widget you draw and
handle yourself. A handler returns `true` when it handled the message; any other
result runs the default (keys, the wheel and context menus go to the parent).
`onpaint` always counts as handled, and nothing is drawn under it.

| Handler | Arguments |
|---|---|
| `onpaint(w, r)` | `r = {x, y, w, h}`: the area to repaint |
| `onmousedown`, `onmouseup`, `onmousemove`, `onwheel (w, m)` | `m = {x, y, button, buttons, mods, inside (up), double (down), wheel}` |
| `onkeydown`, `onkeyup`, `onchar (w, k)` | `k = {hid, key, char, mods}`; `key` is lowercase (`"left"`, `"enter"`, `"f5"`, `"a"`) |
| `onenter`, `onleave`, `onfocusin`, `onfocusout`, `ontheme` | `(w)` |
| `onresize(w, width, height)`, `onenable(w, bool)` | |

`button` is `"left"`, `"right"` or `"middle"`; `buttons` and `mods` are tables of
booleans (`left`, `right`, `middle`; `shift`, `ctrl`, `alt`, `super`). Extra:
`w:capture()` sends the mouse to the widget until every button is up, and
`w.font_height`. Library widgets take no low-level handlers.

Drawing methods work on any widget, only inside `onpaint` (elsewhere they raise).
A color is a palette index 0-15 or a role name as in `ui.color`:
`draw_rect(x, y, w, h, color [, fill])`, `draw_line(x1, y1, x2, y2, color)`,
`draw_circle(cx, cy, r, color [, fill])`, `draw_text(x, y, s, fg [, bg])`,
`draw_bevel(x, y, w, h [, sunken])`, `draw_focus(x, y, w, h)`,
`clip(x, y, w, h)`, `draw_image(x, y, image)`; `text_width(s)` works anywhere.

## Images

`ui.image{file = path}` or `ui.image{data = string}` loads an FVB image onto the
card: an object with `w`, `h`, `slot` and `free()`. A string that is not an FVB
image raises, and so does a file larger than 1 MiB. The module keeps the bytes and uploads them again by itself when the
card loses its images (kshell). An image nobody holds is freed by the garbage
collector; `free()` of an image an image widget shows raises.

`parent:image{x, y, w, h, image = img, frame = true}` shows one (`image` is
readable and writable; `nil` empties it).

## Menus

```lua fragment
win.menu = {
  {"File", {"Open...", id = "open", key = "Ctrl+O"}, "-",
           {"Quit", id = "quit", disabled = true}},
  {"View", {"Grid", checked = true},
           {"Zoom", {"In", id = "zin"}, {"Out", id = "zout"}}},
}
win.onmenu = function(w, id) print("picked", id) end
```

A bar entry is a title followed by its items. An item is a label (`"-"` is a
separator) or a table `{label, id=, key=, disabled=, checked=}`; an item holding
item tables is a submenu. The `id` may be any value (default: the label). `key`
is modifiers `Ctrl+`, `Shift+`, `Alt+`, `Super+` and a character or a key name
(`F1`-`F12`, `Enter`, `Esc`, `Tab`, `Backspace`, `Del`, `Ins`, `Home`, `End`,
`PgUp`, `PgDn`, `Left`, `Right`, `Up`, `Down`, `Space`, `Menu`; any case).
`w:popup_menu(x, y, items)` takes a list of items, one level less deep; the pick
goes to `w.onmenu`, and `w.onmenuclosed` follows.

## Dialogs

`ui.dialog{owner, title, w, h, resizable, ondone}` makes a modal window over
`owner`. Fill it like a window. `d:run()` runs a nested loop until it ends and
returns the result (`"ok"`, `"cancel"`, `"yes"`, `"no"`, or an integer of 0 or
5 and more); `d:close(result)` ends it. A dialog whose owner went (or `ui.quit`
ran) returns `nil, "canceled"`; if the window manager went, `nil, "disconnected"`.

`ui.message_box{owner, title, text, buttons, icon, default, ondone}`: `buttons`
is `"ok"`, `"okcancel"`, `"yesno"` or `"yesnocancel"`; `icon` is `"info"`,
`"warning"`, `"error"` or `"question"`; `default` is 1, 2 or 3. It returns the
result.

`ui.input_box{owner, title, prompt, text, password, ondone}` returns the text, or
`nil, "cancel"`.

Both block, unless `ondone(box, result[, text])` is given: then they return the
box at once and call `ondone` when it ends.

```lua fragment
local name = ui.input_box{title = "Name", prompt = "Your name?", text = "Ada"}
if name then print("hello " .. name) end
```
