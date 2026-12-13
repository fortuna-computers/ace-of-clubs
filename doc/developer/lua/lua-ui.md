# The `ui` module

`/sys/lualib/ui.so` is the [widget library](../gui/ui.md) for Lua: windows, the
built-in widgets, events, timers, menus, dialogs and the clipboard. It needs the
window manager (`/sys/wm`) to be running.

```lua fragment
local ui = require "ui"

local win = ui.window{title = "Hello", w = 200, h = 80}
win:button{x = 10, y = 10, w = 80, h = 24, text = "Quit",
           onclick = function() win:destroy() end}
ui.run()   -- returns when the last window is gone
```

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
| `ui.clipboard()`, `ui.set_clipboard(s)` | the WM's clipboard as text |
| `ui.color(role)` | the palette index of `"face"`, `"text"`, `"text_disabled"`, `"edge"`, `"bevel_light"`, `"bevel_dark"`, `"field"`, `"field_text"`, `"highlight"`, `"highlight_text"` or `"focus"` |
| `ui.dialog{owner, title, w, h, resizable, ondone}` | a modal window, see below |
| `ui.message_box{...}`, `ui.input_box{...}` | see below |

## Properties and methods of every widget

Properties: `x`, `y`, `w`, `h`, `text`, `enabled`, `visible` (reads give the
effective value), `focused` (writing `true` focuses), `font` (0-4), `tab_index`,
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
