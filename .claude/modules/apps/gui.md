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

## Open questions

- [ ] Window manager, message model and controls.
