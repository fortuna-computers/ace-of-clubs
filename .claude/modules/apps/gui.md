# GUI

Built-in application. See [design.md](../../design.md) for the overview.

- A separate application in the style of X on Linux, with a Windows-style API for programs.
- The graphics card does much of the drawing (see [drivers](../kernel/drivers.md)).
- The final goal is to boot straight into the GUI, which the kernel starts as an application.
- In GUI mode, keyboard and mouse events arrive over SPI and go straight to the GUI (see [terminal](../kernel/terminal.md)).

## Window manager (`programs/wm/`, tasks 9.0.3, 9.1)

- The client protocol (queues `/wm`, versions 1-3), the menu bar, the Start menu (`start.menu`), the theme (`[wm]` keys) and window states are described in `doc/wm.md` (kept current by the developing sessions) and in DECISIONS (2026-12-07 "WM menu bar", "Start menu", "window states", "as built").
- Client library: `sdk/wm/` (`wm_proto` shared with the WM); the WM's parts: `wm_menu`, `wm_menubar`, `wm_barparts`, `wm_startmenu`, `wm_start`, `wm_dialog`, `wm_states`, `wm_switcher`, `wm_theme`, `wm_windows`, `wm_clients`.
- Tests: host `programs/wm/test/`, `sdk/wm/test/`; board `wm.t` (`wmtest`), demo `wmdemo`.
- Not seen by eye yet (Andre, by hand): see STATUS "Ask Andre to try".
- Keep the Code map below current when a task adds or splits files (DOCUMENTATION agreement).

## Code map

`programs/wm/`:
- `wm.h`: the WM's shared declarations (state, window table, functions of every wm_*.c) and an overview of the parts.
- `wm.c`: the card (open, GUI mode, writes, events), the main loop, what each card event means for clients; `wm`, `wm list`, `wm reload`.
- `wm_clients.c`: connections, HELLO, clients' requests and drawing, non-blocking sends and backlog, cleanup.
- `wm_windows.c`: the window table, frames (boxes, zones, shadow), the desktop and the card's window commands.
- `wm_menubar.c`: the menu bar and the open drop-downs and submenus (draws `wm_menu` rules, sends MENU).
- `wm_barparts.c`: the bar's own titles (Start, Windows, Wi-Fi, clock) as small menus; the Wi-Fi one ends with "Configure..." (opens `/sys/wificonf`).
- `wm_start.c`: the Start menu's items; launching and reaping programs, `start_open_app` (start a program or raise its window), About, kshell, Quit GUI, Restart, Turn off.
- `wm_dialog.c`: the WM's own dialogs (confirmations, About).
- `wm_switcher.c`: the Alt+Tab switcher box.
- `wm_menu.c`, `wm_menu.h`: menu sets, layout, shortcuts and navigation rules (plain C, host-tested).
- `wm_startmenu.c`, `wm_startmenu.h`: Start menu items from `start.menu` files and command-line splitting (plain C).
- `wm_status.c`, `wm_status.h`: the clock's text and the Wi-Fi drop-down's lines and items (plain C).
- `wm_states.c`, `wm_states.h`: most-recently-used order, Alt+Tab keys, maximize and restore rectangles (plain C).
- `wm_theme.c`, `wm_theme.h`: the theme's keys, defaults and checks from the `[wm]` settings (plain C).
- `wm_route.c`, `wm_route.h`: mouse-motion merging, the pointer grab, the escape keys (plain C).
- `wm_batch.c`, `wm_batch.h`: a client's DRAW or UPLOAD messages put back together as one write (plain C).
- `wm_popupmenu.c`: popup (context) menus (`MENU_POPUP`): runs `wm_menu`'s popup mode with the bar's list drawing (task 9.2.9).
- `wm_alloc.c`, `wm_alloc.h`: window ids and the card's image and font slots (plain C).
- `wm_clip.c`: the clipboard's store (task 9.2.13): one reference-counted buffer, its checks (64 KB, type, UTF-8); the CLIP_GET stream and CLIP_SET's batch are in `wm_clients.c` (plain C, host-tested).
- `test/`: host tests `test_wm_menu.c`, `test_wm_parts.c`, `test_wm_start.c`, `test_wm_states.c`, `test_wm_clip.c`.

`sdk/wm/`:
- `wm_client.c`, `wm_client.h`: the client library (queues, HELLO, windows, drawing, events).
- `wm_proto.c`, `wm_proto.h`: message packing and unpacking, shared with the WM.
- `test/test_wm_proto.c`: host test of the protocol.

`sdk/ui/` (the widget library, whose Code map is in [ui.md](ui.md)):
- `ui_context.c`: the library side of popup menus: `ui_popup_menu` sends `MENU_POPUP`, `MENU_POPUP_DONE` comes back as `UI_MENU` / `UI_MENU_CLOSED`; context-menu bubbling (`UI_MSG_CONTEXT`).

## Open questions

- [ ] Window manager, message model and controls.
