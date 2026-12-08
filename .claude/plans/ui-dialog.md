# Plan: task 9.2.12a, modal windows (WM owners + `ui_dialog_*`)

Window-modal dialogs: the window manager learns that a window has an
**owner** and is **modal** (protocol change), and the widget library gets
custom dialogs (`ui_dialog_new` / `ui_dialog_end` / `ui_dialog_run`). The
message box and input box are 9.2.12b (`ui-msgbox.md`), built on this.
**Needs 9.2.3, 9.2.5 (built).** Read first: DECISIONS "Dialogs (9.2.12)",
"Widget library core (9.2.1)", "WM window states (9.1.3)", "WM menus, Start
menu and window states as built"; `doc/wm.md` "The protocol", "Window
states"; `sdk/wm/wm_proto.h`, `sdk/wm/wm_client.h`; `programs/wm/wm.h`,
`wm_windows.c` (`win_create`, `win_destroy`, `win_focus_changed`,
`win_set_state`, `win_activate`, `win_frame_button`), `wm.c` (`route`, the
key path), `wm_switcher.c`, `wm_barparts.c` (`windows_menu`),
`wm_states.c/.h`; `sdk/ui/ui_backend.h`, `ui_window.c`, `ui_loop.c`,
`ui_widget.c` (deferred destroy).

## Decisions taken (Andre, 2026-12-07)

1. **The WM knows owners and modality** (not a library-only block).
2. **Window-modal:** a dialog blocks only its owner; the program's other
   windows keep working. A NULL owner: no owner, centered on the screen,
   blocks nothing.
3. **Owner moved:** the dialog stays where it is.
4. **API: asynchronous core plus a blocking wrapper**: `ui_dialog_end` fires
   `UI_DIALOG_DONE`; `ui_dialog_run` is a nested loop that returns the result.
5. The protocol sketch below was accepted as proposed.

## Protocol (version +1: 6, or 7 if 9.2.13 bumped it first)

- `WINDOW_CREATE`: flag bit 3 `WM_WINDOW_MODAL`; a new field **owner**
  (u16, 0 = none) appended after the title. `wm_window_spec` gains
  `int owner` (0 none) and `bool modal`; designated initializers that leave
  them out keep today's behavior.
- Refusals (REPLY status): `EINVAL` for an owner without `modal` (reserved
  for owned non-modal windows later), an owner that is a popup or doesn't
  exist, `modal` with `popup`; `EPERM` for another program's owner.
- `LIST_WINDOW`: flag bit 7 modal, and **owner** (u16) appended after the
  title; `wm list` prints `owner N` for owned windows.
- `WINDOW_STATE` on an owned dialog: `EINVAL` (its state follows its
  owner). `MENU_SET` and `MENU_POPUP` on a blocked owner still work (the
  menus show again when the dialog closes; a popup menu request is refused
  `EINVAL` while blocked, as it couldn't be used).
- Update `doc/wm.md` (protocol tables, `wm_window_spec`, a "Modal windows"
  section with the rules below) in the same commit: it's the interface.

## The WM's rules

Call the windows a dialog owns, directly or through dialogs it owns, its
**chain**; the **top** of a window is the last dialog of its chain (the
window itself when it owns none). A window is **blocked** while it owns a
dialog. One owner may own several dialogs (two `ui_dialog_new` on the same
owner): the top is the newest.

- **Placement:** with `WM_PLACE_AUTO` and a size, the dialog's frame is
  centered over its owner's frame (no owner and modal: over the work area),
  then moved inside the work area (below the bar). Size 0: the card's
  automatic placement as today.
- **Frame:** an owned dialog gets the WM's dialog zone set (move, close; no
  minimize or maximize), whatever `fixed` says.
- **Owner minimized when the dialog is created:** the WM restores the owner
  first (the user must see the question; provisional, OPEN_QUESTIONS).
- **Focus:** created dialogs are focused (as today). Whenever the card's
  focus lands on a blocked window (a click on it, its title bar dragged,
  `focus_elsewhere`'s pick), the WM sets the focus to its top
  (`fc_set_focus` raises it). The owner is never told it has the focus.
- **Mouse:** button and motion events for a blocked window's client part
  are dropped (`route` in `wm.c`; a pointer grab started before the dialog
  opened ends: `wm_window_gone`-like call on the owner). Frame buttons on a
  blocked window: close is ignored (focus goes to the top), minimize and
  maximize work.
- **Owner's popups** (drop-down lists, popup menus): when a dialog opens
  over a window, its program's popups get `POPUP_OUTSIDE` and an open popup
  menu on that window is dismissed (`MENU_POPUP_DONE`, not picked).
- **States:** minimizing a window minimizes its chain with it; restoring it
  restores the chain and focuses its top. Maximize/restore of the owner
  leaves its dialogs where they are.
- **Alt+Tab and the Windows menu** skip owned dialogs; picking a blocked
  window activates its top (`win_activate`).
- **Destroy:** destroying a window destroys its chain first (no events to
  the program: it asked). A client's disconnect is unchanged (all go).
- Pure, host-tested helpers in `wm_states.c/.h`:
  `wm_rect wm_center_over(wm_rect over, int w, int h, wm_rect work)` and
  `uint16_t wm_modal_top(uint16_t id, uint16_t (*dialog_of)(void *, uint16_t), void *ctx)`
  (follows the chain; a loop guard of `WM_WINDOWS_MAX` steps). `win_t`
  gains `uint16_t owner` and `bool modal`.

## Library API (`sdk/ui/ui.h`)

```c
// Results of dialogs (UI_DIALOG_DONE's int, ui_dialog_run's return).
enum { UI_ID_OK = 1, UI_ID_CANCEL, UI_ID_YES, UI_ID_NO };

// A modal window over owner (NULL: no owner, centered on the screen),
// client part w x h (both > 0), placed by the WM; flags as ui_window_new.
// Fill it with widgets like any window.
ui_window *ui_dialog_new(ui_window *owner, const char *title, int w, int h, unsigned flags);
// Close it with result (>= 0): UI_DIALOG_DONE (arg int *) on the dialog,
// then it is destroyed (deferred, like ui_widget_destroy). 0, or -1 and
// errno (EINVAL: not a dialog, already ended, result < 0).
int ui_dialog_end(ui_window *dlg, int result);
// Run a nested loop until dlg ends: its result, or -1 and errno
// (ECANCELED: its owner was destroyed or ui_quit ran; ECONNRESET: the WM
// is gone). UI_DIALOG_DONE still fires first.
int ui_dialog_run(ui_window *dlg);
```

- New window event `UI_DIALOG_DONE` (after `UI_CONTEXT` in the enum; arg
  `int *`: the result, or -1 when aborted, with errno set as above).
- Close box on a dialog with no `UI_CLOSE` callback: `ui_dialog_end(dlg,
  UI_ID_CANCEL)` (instead of destroying). Esc with no cancel widget set on
  a dialog: the same.
- A dialog over another dialog: allowed (`owner` may be a dialog).
- **Aborts:** destroying the owner (or `ui_exit`) first ends each dialog of
  its chain, newest first, with -1/`ECANCELED`, then destroys them; the WM
  going ends them with -1/`ECONNRESET`. Destroying the dialog itself with
  `ui_widget_destroy` = `ui_dialog_end(dlg, UI_ID_CANCEL)` first.
- **`ui_dialog_run`, the nested loop:** the same wait as `ui_run` (poll on
  the WM's fd and watched fds with the next timer as timeout, then
  `ui_dispatch`), factored out of `ui_run` into one helper in `ui_loop.c`
  that both use, so timers, fd watches and other windows keep working.
  Rules:
  - `ui_quit` inside: every running `ui_dialog_run` ends its dialog with
    -1/`ECANCELED`, and the outer `ui_run` returns too (the quit flag stays
    set until the outermost loop returns).
  - Nested runs are a stack: a run returns only when its own dialog ended
    and every run started inside it has returned. A dialog ended while an
    inner run is active keeps its result for its own run.
  - Calling `ui_dialog_run` on an ended dialog or a non-dialog: -1/`EINVAL`.
  - The last window gone doesn't end a nested run (its dialog is a window).
- Backend: `uib_window_create` gains `int owner` (WM id, 0 none) and `bool
  modal`; `ui_backend_wm.c` passes them in `wm_window_spec`;
  `fake_backend.c` records them.
- New file `sdk/ui/ui_dialog.c` (dialog state on the window: its owner
  widget, ended flag, result; end, run, the abort walk). Add it to the
  Code map in `.claude/modules/apps/ui.md`. Touch `kernel/main/rom.cmake`
  (the glob is read at configure time).

## Steps

1. `wm_proto`: flag, owner field (encode/decode), LIST_WINDOW owner and
   flag, version +1; `test_wm_proto.c` round trips and the refusals that
   decode catches.
2. `wm_client`: `wm_window_spec.owner/modal`, `wm_list` owner; `wm list`
   prints it (`programs/wm/` command).
3. WM: `win_t` fields, the pure helpers + `test_wm_states.c` cases, then
   create (validation, placement, frame, restore owner, popups out),
   focus redirect, mouse drop, frame buttons, states, switcher and Windows
   menu, destroy cascade.
4. `doc/wm.md`.
5. Library: backend args, `ui_dialog.c`, the `ui_loop.c` helper, window
   proc changes (close box, Esc), abort on owner destroy and WM gone.
6. Host tests `sdk/ui/test/test_ui_dialog.c` (below).
7. Board: `wmtest` and `uitest` checks (below); `uidemo` gets a "Dialogs"
   window: a button opening a custom dialog (async) and one opening a
   nested dialog with `ui_dialog_run`, showing the result in a label.
8. Code map, `.claude/COVERAGE.md` lines for the new board checks.

## Tests

Host, WM (`test_wm_states.c`): center over a window; over a window near
the screen's edge (moved inside); bigger than the work area (top-left of
it); no owner (centered on the work area); `wm_modal_top` with no dialog,
a chain of 3, two dialogs on one owner (newest), a broken chain (an id not
found ends it), a cycle (guard stops).

Host, protocol (`test_wm_proto.c`): WINDOW_CREATE with owner and modal
round-trips; owner 0; LIST_WINDOW owner round-trips; an old-length
WINDOW_CREATE (no owner field) is refused.

Host, library (`test_ui_dialog.c`, fake backend):
- `ui_dialog_new` passes owner's WM id and modal; NULL owner passes 0;
  w or h 0 → EINVAL; owner a non-window widget → EINVAL.
- `ui_dialog_end` fires `UI_DIALOG_DONE` with the result once; a second
  end → EINVAL; result < 0 → EINVAL; the window is destroyed after the
  dispatch (backend destroy logged).
- Close box (injected CLOSE_REQUESTED) without callback → DONE with
  `UI_ID_CANCEL`; with a `UI_CLOSE` callback → only the callback.
- Esc with no cancel widget → `UI_ID_CANCEL`; with a cancel button → the
  button's click (the program's handler decides).
- `ui_dialog_run`: a timer ends the dialog with 3 → returns 3; a timer
  calls `ui_quit` → -1/ECANCELED and a following `ui_run` returns at once;
  nested: outer run, inner run, a timer ends the outer first → the inner
  still runs, then the outer returns its result; destroying the owner
  inside a run → -1/ECANCELED, DONE got -1; the fake WM dropping the
  connection → -1/ECONNRESET.
- `ui_widget_destroy(dlg)` → DONE with `UI_ID_CANCEL`.
- A dialog over a dialog: destroying the root owner ends both, newest
  first.

Board, `wmtest` (raw `wm_client`): modal with owner → GEOMETRY centered on
the owner's (frame math with the insets), FOCUS in for the dialog, not for
the owner; `wm_list` shows owner and modal; owner without modal, popup
owner, another client's owner (the `hold` child's window) → the expected
errno; `WINDOW_STATE` on the dialog → EINVAL error event; destroying the
owner → the dialog gone from `wm_list`; minimizing the owner
(`wm_window_state`) → both minimized in `wm_list`, restoring → both back,
the dialog focused.

Board, `uitest`: `ui_dialog_new` over a window → centered geometry, focus
on the dialog; `ui_dialog_end` from a timer inside `ui_dialog_run` returns
the result; owner destroyed inside a run → ECANCELED.

Manual (`uidemo` "Dialogs"; Andre): clicking the blocked owner raises the
dialog; its close box does nothing; Alt+Tab and the Windows menu show one
entry; minimize/restore the owner; drag the owner (dialog stays).

## Open (provisional, record in OPEN_QUESTIONS)

- Owner minimized at creation: restored by the WM.
- Close box on a blocked window ignored; minimize and maximize allowed.
- Owned non-modal windows (tool palettes): reserved, refused now.
- Application-modal (block all the program's windows): not done; a flag later.
- No visual cue (flash, beep) when the user clicks a blocked owner.
