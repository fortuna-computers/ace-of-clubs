# Plan: 9.2.14a Lua binding of the widget library (`ui.so`), standard widgets

## Goal
A built-in Lua C module `ui` (`/sys/lualib/ui.so`) over `sdk/ui/ui.h`: windows,
every built-in widget kind, events, the loop, timers, menus, dialogs, message and
input boxes, the clipboard. Custom widgets, drawing and images are 9.2.14b
(`plans/ui-lua-custom.md`), which builds on this. fd watches are a later task
(9.2.16); `ui.fd`/`ui.dispatch`/`ui.next_timeout` let a script poll by itself meanwhile.

## Decisions (Andre, 2026-12-08)
1. **Objects with properties.** Widgets are userdata. State is read and written as
   fields (`lbl.text = 'x'`, `chk.checked`); actions are methods (`w:destroy()`).
   Constructors are methods of the parent and take one table, where any settable
   property or handler may also be given: `win:button{x=10, y=40, w=80, h=24,
   text='OK', onclick=fn}`. Windows: `ui.window{title=, w=, h=, resizable=}`.
2. **The tree owns widgets.** A widget lives until `w:destroy()`, or until its parent
   or window goes (close box with no `onclose`, dialog ended, `ui.exit`), whatever
   Lua holds. The module keeps each live widget's userdata and handlers. After
   destruction the object is dead: `w.alive` is false, `w.kind` still works, and
   anything else raises `ui: widget destroyed`.
3. **Errors raise.** Bad arguments, dead widgets, unknown properties and C failures
   (NULL / -1) raise a Lua error naming the call and the errno text, e.g.
   `ui.window: no window manager (No such file or directory)`. Exception: a dialog
   that is aborted (owner destroyed, `ui.quit`) is a result, not an error (below).
4. **Handler errors propagate.** A handler that raises stops the loop: `ui.run()` (or
   the blocking call that was running) re-raises it with its traceback.
5. **Lua-style indexes.** List rows from 1. Text selections are byte positions
   `(i, j)`, 1-based and inclusive like `string.sub`; an empty selection at `i` is
   `(i, i-1)`. "None" is `nil`.
6. **Strings for constants:** `align = 'center'`, `buttons = 'yesno'`,
   `icon = 'question'`, results `'ok' | 'cancel' | 'yes' | 'no'`, colors by role
   name (`'face'`, `'text'`...) where a role is asked for.
7. **Handler names `on<event>`**, lowercase run together: `onclick`, `onchange`,
   `onactivate`, `onclose`, `onresize`, `onmenu`, `onfocus`, `onlost`,
   `oncontext`, `onmenuclosed`, `ondone`, `ondestroy`. Each handler gets the
   widget first.
8. **Menus by id:** items carry an `id` (any non-nil Lua value; default: the
   label); picks call `onmenu(w, id)` on the window (menu bar) or on the widget
   that opened a popup menu.
9. **Dialogs and boxes: blocking unless `ondone` is given.** Without it the call
   runs a nested loop (other windows and timers go on) and returns the result; with
   it, the call returns the dialog at once and calls `ondone` later.
10. **New C event `UI_DESTROYED`** (interface change, approved): see step 1.
11. **Tests on the host and the board** (step 9, step 10).

## Steps
1. **`UI_DESTROYED` in the C library** (`sdk/ui/ui.h`, `sdk/ui/ui_widget.c`). New
   event in the first enum block (after `UI_DIALOG_DONE`): "any widget: about to
   be freed (arg NULL); fires children first, after the proc's `UI_MSG_DESTROY`;
   no calls on w in the callback". Emit it in the free path at
   `ui_widget.c:228`, after `ui__send(w, UI_MSG_DESTROY, NULL)`. It must also
   fire for widgets freed by `ui_exit`, dialogs ending and close boxes. Host test
   in `sdk/ui/test/test_ui.c`: order (child before parent), a window closed by its
   close box, `ui_exit`, a destroy inside a callback (deferred: fires after the
   dispatch).
2. **Module skeleton** in `programs/lualib/ui.so/` (a folder named `*.so` is a
   module, built by `rom_program` in `kernel/main/rom.cmake`). Files (prefix
   `lui_` to keep them apart from the library's `ui_*`):
   - `lui.h`: internal header (one line per file on its job).
   - `lui.c`: `luaopen_ui`, the module functions (loop, timers, clipboard, theme,
     init/exit), the pending-error machinery.
   - `lui_object.c`: userdata, the live-widget registry, `__index`/`__newindex`
     through per-kind tables, the common properties and methods, constructors.
   - `lui_kinds.c`: the per-kind property/method tables (data: `{name, get, set}`
     and `{name, fn}` arrays per kind, the common table searched after the kind's).
   - `lui_menu.c`: Lua menu tables to `wm_menu_item` arrays and id maps; key strings.
   - `lui_dialog.c`: dialogs, message box, input box.
   Build: the `.so` branch of `rom_program` passes no extra sources today. Give it
   `${program_sources_${base}}` like programs, and set
   `program_sources_ui.so ${ACE_UI}` (the library is static, compiled into the
   module as into a program; one copy per process). Check that the module's
   symbol check passes (every libc call the library makes is already allowed for
   programs; the module export map keeps only `luaopen_ui`). Programs folder
   CMake globs are read at configure time: touch `kernel/main/rom.cmake`.
3. **Objects and lifetime** (`lui_object.c`). Userdata `{ ui_widget *w; const
   lui_kind *kind; }` with one metatable. A registry table maps
   `lightuserdata(w)` → userdata (strong ref while alive); each userdata's user
   value is a table holding its handlers, `data`, shadows of write-only C state
   (title, font, tab index, flags, progress range) and menu id maps. Every
   wrapped widget gets the binding's C `UI_DESTROYED` callback: it calls Lua
   `ondestroy` if set, then sets `w = NULL`, clears the user value and drops the
   registry entry. Widgets made by the library (a message box's buttons, the input
   box's field) are wrapped lazily when C hands them out (`parent`, `window`,
   `focused`), with kind `'widget'` (common properties only).
   **Current state for callbacks:** keep the `lua_State *` of the binding entry
   point that is running (set on entry to every module function and method,
   restored on return), so callbacks run on the caller's thread, coroutines
   included.
4. **Common properties and methods** (every kind). Properties: `x`, `y`, `w`, `h`
   (rw; setting calls `ui_widget_move`, which makes the size explicit), `text` (rw),
   `enabled`, `visible` (rw; reading gives the effective value, through the
   parents, as `ui_widget_enabled`/`visible`), `focused` (r: `ui_widget_has_focus`;
   writing `true` focuses), `font` (0-4), `tab_index`, `focusable`, `parent`,
   `window`, `kind`, `alive` (r), `data` (any Lua value, for the program). An
   unknown field raises `ui: no property 'x' in button` (catches typos). Methods:
   `destroy()`, `focus()`, `move(x, y, w, h)`, `invalidate([x, y, w, h])`,
   `edit('cut'|'copy'|'paste'|'select_all')` (returns true when done, false when
   not applicable), `popup_menu(x, y, items)`, `selected_radio()` (the selected
   radio among its children, or nil). Handlers `oncontext(w, {x, y, keyboard})`,
   `onmenu(w, id)`, `onmenuclosed(w)`, `ondestroy(w)` on any widget. Setting a
   handler calls `ui_on` with the binding's C callback; setting `nil` removes it
   (matters for `onclose`: with none, the close box destroys the window).
5. **Kinds** (`lui_kinds.c`), property → C call; creation-only keys marked (c):
   - window `ui.window{title, w, h, resizable (c)}`: `title`, `menu` (rw: the
     table given), `default`, `cancel` (rw: widgets), `focused_widget` (r), `id`
     (r); `onclose`, `onresize(w, width, height)`, `onmenu`, `onfocus(w, bool)`,
     `onlost(w)`.
   - label `align`; button `onclick`; check `checked`, `onchange`; radio
     `selected` (writing `true` = `ui_radio_set`; `false` raises), `onchange`.
   - field `password`, `max_length`; methods `select(i, j)`, `selection()` →
     `i, j`; `onchange`, `onactivate`.
   - area `nowrap (c)`, `readonly`, `max_length`; methods `append(s)`, `select`,
     `selection`; `onchange`, `onactivate`.
   - scroll `vertical (c, default true)`, `min`, `max`, `page`, `value`, `step`
     (setting one of min/max/page calls `ui_scroll_set` with the others' shadows);
     `onchange`.
   - list `multi (c)`; `count`, `current`, `selected` (r: first selected row or
     nil; w: a row selects it, nil selects none), `items` (w: an array of strings
     or `{text, value}`; r: an array of the texts); methods `add(text [, value])` →
     row, `insert(row, text [, value])`, `remove(row)`, `clear()`, `text(row)`,
     `value(row)`, `set_text(row, s)`, `set_value(row, v)`, `is_selected(row)`,
     `select(row [, on])`, `select_none()`, `show(row)`; `onchange`, `onactivate`.
     Row values are any Lua value, kept in the user value table (an array shifted
     with the rows; the C `intptr_t` is unused).
   - dropdown: the list's row properties and methods, plus `rows`, `open` (rw);
     `onchange`.
   - group `text`; progress `min`, `max`, `value`, `show_text`, `busy`.
   Conversions: C `[start, end)` 0-based ↔ Lua `(start + 1, end)`; rows C `i` ↔
   Lua `i + 1`. Out-of-range rows raise.
6. **Menus** (`lui_menu.c`). Menu bar: `win.menu = { {'File', {'Open...', id='open',
   key='Ctrl+O'}, '-', {'Quit', id='quit', disabled=true}}, {'View', {'Grid',
   checked=true}, {'Zoom', {'In', id='zin'}, {'Out', id='zout'}}} }`: a top-level
   entry is a title (depth 0), its entries items (1), an item holding item tables
   is a submenu (2); `'-'` is a separator. Popup menus are one level lower (items
   depth 0, submenus 1). The binding numbers the C ids from 1 per set and keeps
   id → Lua id in the window's (bar) or widget's (popup) user value; the popup's
   map lives until its `UI_MENU_CLOSED`. `key` strings: modifiers `Ctrl+`,
   `Shift+`, `Alt+`, `Super+` then one character or a key name (`F1`-`F12`,
   `Enter`, `Esc`, `Tab`, `Backspace`, `Del`, `Ins`, `Home`, `End`, `PgUp`, `PgDn`,
   `Left`, `Right`, `Up`, `Down`, `Space`, `Menu`; case-insensitive), encoded as
   `uidemo.c` encodes its shortcuts (a character, or `WM_KEY_HID(code)`). Put the
   name ↔ HID table in data (9.2.14b reuses it for key events). A bad key string or
   item raises.
7. **Loop, timers, clipboard, theme** (`lui.c`). `ui.init()` (explicit, optional:
   the first call that needs the WM does it), `ui.exit()`, `ui.run()`, `ui.quit()`,
   `ui.dispatch()`, `ui.fd()`, `ui.next_timeout()`; `ui.timer(ms, fn [, repeat])` →
   timer object with `:cancel()`, `fn(timer)`; `ui.clipboard()` → string,
   `ui.set_clipboard(s)`; `ui.color(role)` → palette index. A `__gc` on the module's
   state calls `ui_exit` when Lua closes.
   **Pending error:** each C callback calls Lua through `lua_pcall` with a
   traceback handler. On error it keeps the first message, calls `ui_quit()`, and
   returns. `ui.run`, `ui.dispatch`, `d:run()` and the blocking boxes re-raise it
   when they return; `ui_quit` already ends nested runs with ECANCELED.
   `ui.run` raises on ECONNRESET (the WM is gone).
8. **Dialogs** (`lui_dialog.c`). `ui.dialog{owner, title, w, h, resizable, ondone}`
   → a window-kind object (kind `'dialog'`) with `d:run()` → result, and
   `d:close(result)`. Results: `'ok'`, `'cancel'`, `'yes'`, `'no'` ↔ `UI_ID_*`;
   other results are integers ≥ 0 except 1-4 (raise). Aborted (C -1): `run`
   returns `nil, reason` (`'canceled'` for ECANCELED, `'disconnected'` for
   ECONNRESET), and `ondone(d, nil, reason)`, unless a pending handler error is
   re-raised instead.
   `ui.message_box{owner, title, text, buttons = 'ok'|'okcancel'|'yesno'|
   'yesnocancel', icon = 'info'|'warning'|'error'|'question', default = 1|2|3,
   ondone}` → result string (blocking) or the box. `ui.input_box{owner, title,
   prompt, text, password, ondone}` → the text, or `nil, 'cancel'` (blocking);
   `ondone(box, result, text)`. Both use the non-blocking C calls with the
   binding's `UI_DIALOG_DONE` callback (it copies the input box's text) and
   `ui_dialog_run` for the blocking form.
   If 9.2.21 is developed first: `ui.file_dialog{owner, mode = 'open'|'save', title,
   path, filter, ondone}` → the path, or `nil, 'cancel'` (blocking), like the input box.
   If 9.2.20 is done: `ui.font_dialog{owner, title, font, ondone}` → the font
   (0-4), or `nil, 'cancel'` (blocking); `ondone(d, result, font)`.
9. **Host tests** (`make test`, `kernel/Makefile`). Build the vendored Lua
   (`programs/lua/*.c` without `lua.c`; `-w`, no `lua_ace.h`) once into
   `$(HOST_BUILD)/liblua.a`. Harness `programs/lualib/ui.so/test/test_lui.c`:
   opens a state with the standard libraries, puts `luaopen_ui` in
   `package.preload`, exposes the fake backend as a global `fake` table (`reset`,
   `log`, `clear`, `count`, `press`, `press_mods`, `move`, `key`, `wm`,
   `geometry`, `advance`, `clip`, `clip_put`, `fail_next_event`), and runs each
   `test/*.lua` given on its command line; a failing `assert` fails `make test`.
   Link with the library's host sources and `fake_backend.c` as the ui tests do.
   Scripts and what they check (look for corner cases):
   - `objects.lua`: construction from tables (each kind, handlers in the table),
     every property read back, unknown property and wrong type raise, `data`,
     creation-only keys refused after creation.
   - `lifetime.lua`: destroy a parent → children dead; close box without
     `onclose` → window dead; `ondestroy` order; a dead widget raises; a widget
     unreachable from Lua stays alive (`collectgarbage()` then an injected click
     still runs its handler); `ui.exit` kills everything.
   - `events.lua`: click → `onclick`; field typing → `onchange`, Enter →
     `onactivate`; list selection rows and values after insert/remove; selection
     positions (empty, whole text, multibyte UTF-8); setting `onclose = nil`.
   - `errors.lua`: a handler error comes out of `ui.run` with its message; a C
     failure raises with the errno text; an error inside a blocking box's nested
     run ends both runs and comes out once.
   - `menus.lua`: bar and popup encoding (fake's `menu item` lines, depths, flags,
     keys), ids mapped back (string, number, default label), bad items raise.
   - `dialogs.lua`: blocking message box ended by an injected click on its button
     (from a timer, `fake.advance`), input box text, `ondone`, owner destroyed →
     `nil, 'canceled'`.
10. **Board test** `test/board/uilua.t` running `/sys/lua /sys/tests/uilua.lua`
   (`programs/tests/uilua.lua`, a file in the ROM like `dltest.lua`). Like `uitest`,
   the script starts `/sys/wm` itself (`posix.spawn`) and waits for `ui.init` to
   succeed. It checks that `require 'ui'` loads (the module, the library and the
   symbol check on the board), one widget of each kind, a menu bar, a popup menu
   opened, timers firing, a clipboard round trip, a dialog ended by a timer, and
   `ui.run` ending with the last window; prints `uilua: N passed, 0 failed`.
   Add the file to COVERAGE.md.
11. **Docs** (same commit): `.claude/modules/apps/ui.md` gets a "Lua binding"
   section with a Code map of `programs/lualib/ui.so/`, and the `UI_DESTROYED`
   line; `.claude/modules/apps/interpreter.md` lists `ui` among the built-in modules.
   Delete this plan file.

## Size
Larger than usual (estimate ~1,800 lines of C plus ~500 of tests). If it grows past
that while building, stop after steps 1-7 with field/area/list/dropdown working,
commit, and leave dialogs (step 8) as 9.2.14a2, noting it in the commit message.

## Open (provisional, record in OPEN_QUESTIONS "Lua ui binding")
- Windows take a table like the other constructors (`ui.window{title=...}`), not
  positional arguments.
- Integer dialog results 1-4 are refused (they would come back as strings).
- `enabled`/`visible` read the effective value, write the widget's own.
- Library-made widgets are wrapped with kind `'widget'`.
- An item with no `id` uses its label as id.
- Input box: the default 255-byte limit (no `max_length` key).
