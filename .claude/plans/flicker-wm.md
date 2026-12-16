# 16.28b: WM menus and popups without flicker

## Goal
The Start menu, the app menus, right-click menus, the calendar and the volume drop-down stop flickering on hover and on a volume drag (Andre, BUGS.md 2026-12-15).

## Decisions
ui.md "GUI flicker (16.28)", part (1). What the code needs beyond it:
- Card facts (`~/prj/fortuna-graphics-card/doc/protocol.md`, "Window double buffer (0x9B, 0x9C)"): 0x9B on gives a popup a back buffer of 2 x ((w + 1) / 2) x h bytes; drawing to the client part goes there; 0x9C swaps at the next VSync (the commands after it wait for it); the card repaints a buffered window by itself on Expose, except one whole-client Expose when the buffer is made. The back buffer after a swap holds the frame before last, so a buffered window is always redrawn whole. A 0x9B the card can't fit is refused and only logged on the card: the WM must check the info answer first.
- The existing pattern: game windows ask with `fc_info` and decide in `wins_card_info` (`programs/wm/wm/wm_windows.c:553-590`, `wm_double_fits` in `wm_alloc.c:56`). The info answer reaches `wins_card_info` from `wm.c:640-647`.
- Every WM popup is made by `bar_create_popup` (`wm_menubar.c:91`) and drawn by `draw_bar`, `bar_draw_list` (also used by `wm_popupmenu.c:44,49`), `calview_draw`, `volview_draw`; Exposes go through `bar_exposed` (`wm_menubar.c:250`) and the popup menu's equivalent.

## Steps
0. Read 16.28a's result (its commit message, or the log it added): if it shows another source of the menu flicker than the `fc_clear` + whole redraw, stop and tell Andre.
1. Back buffer bookkeeping in `wm_menubar.c`: a small table (id, pending, on) for the WM's own popups and the bar. `bar_create_popup` marks the new id pending and sends `fc_info`; `bar_destroy_popup` drops it. The bar asks once at `bar_setup` (and after a theme change or recover if its size changes).
2. Share one info answer: `wins_card_info` returns the memory it left (`uint32_t`), and `wm.c` passes it to a new `bar_card_info(const FcInfo *, uint32_t avail)`, which turns 0x9B on for each pending popup that still fits (`wm_double_fits`), subtracting as it goes. Game windows keep priority. Log one line per popup turned on or left without ("menu 12: back buffer on (180x240)" / "... no room, drawing on screen").
3. Present: one helper `bar_present(wm_cmd *c, uint16_t id)` appends `fc_swap_window(id)` when that id is buffered, and every popup draw function ends with it before its last flush. A buffered popup always draws whole (frame, all rows).
4. Single-buffered fallback for the lists: `bar_draw_list` gets the previous lit rows; when not buffered and not answering an Expose, it skips `bar_draw_frame` and redraws only the rows whose lit state changed (each row: fill its rectangle with its final color, then its text). Exposes and buffered popups draw whole. The volume view, the calendar and the bar keep their whole redraw unbuffered (rare fallback).
5. Tests: WM host tests (`programs/wm/wm/test/`): `bar_card_info` takes only what fits, in order, after app windows; a buffered popup's draw ends with a swap and an unbuffered one has none; a hover on an unbuffered list sends commands for two rows only and no clear. Board: `wm.t` still passes; Andre checks by hand that hovering the Start menu and dragging the volume no longer flicker (add to COVERAGE "Checks by hand").
6. Docs: `doc/internals/wm-protocol.md` (or the WM internals page that describes the bar) gets one paragraph on the menus' back buffers; `.claude/modules/apps/gui.md` Code map if a file is added. Delete this plan in the commit.

## Open
- The switcher (`wm_switcher.c`) and the WM dialogs (`wm_dialog.c`) also start with `fc_clear`; not in this task unless 16.28a shows them flickering (then the same `bar_present` path applies).
