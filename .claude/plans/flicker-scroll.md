# 16.28d: scrolling by moving pixels (helper, Help/Markdown view, text area)

## Goal
Scrolling Help (scroll bar drag, wheel, keys) and Notepad's text no longer flickers: the card moves the pixels already shown and only the strip scrolled in is painted (Andre, 2026-12-15).

## Decisions
ui.md "GUI flicker (16.28)", part (3). Card facts (`~/prj/fortuna-graphics-card/doc/protocol.md`, "Scroll in GUI mode (0x2E)"): scrolls the target part within the clip rectangle (0x9A); positive dy moves the contents up; the strip scrolled in gets the given color; source pixels that didn't show (covered, off screen) are filled and reported as Exposes of that part (client coordinates) after the scroll. Clients may send it in a draw batch (`sdk/game/game_draw.c:168` does); the WM doesn't parse batches (`doc/developer/gui/wm-client.md`). Exposes already invalidate (`ui_input.c:406`). The WM's monitor uses it the same way (`wm_monitor.c:265-270`): no smoke test needed.

## Steps
0. Read 16.28a's and 16.28c's results; 16.28c must be done first (rows paint without a full fill).
1. Helper in `ui_paint.c`, declared in `ui_internal.h` (private, no public API): `void ui__scroll_area(ui_widget *w, ui_rect r, int dx, int dy, int fill)`: r in w's coordinates. It records a pending scroll on the window (one per window and rectangle; a second one before the flush adds to it), shifts w's pending dirty rectangle inside r by (dx, dy), and dirties the strip scrolled in. When |dy| >= r.h or |dx| >= r.w, or a different rectangle is already pending, it just invalidates r.
2. Flush: before painting a window, emit for each pending scroll: set clip (the rectangle in window coordinates, cut by the widget's parents) and `fc_scroll`, then paint as today. A widget hidden or destroyed with a pending scroll drops it.
3. `ui_doc` (Help, Markdown view, `sdk/ui/ui_doc.c`): its top changes (:94-116, :278, :378-390, :450) call the helper on the text area instead of invalidating the whole widget. The scroll bar repaints itself (16.28c).
4. `ui_area`: `scroll_to` (`ui_area.c:180-187`) and `bar_changed` (:195-207) use the helper (vertical by rows; horizontal by cells).
5. Tests (fake backend): a one-row scroll emits one set-clip + scroll and paints only one row's strip; two scrolls before a flush emit one scroll of the sum; a scroll larger than the view repaints it whole with no scroll command; a pending dirty row moves with the scroll; an Expose after a scroll repaints its rectangle. Board: `ui.t`; Andre drags Help's scroll bar and checks by hand (COVERAGE).
6. Docs: `doc/developer/gui/ui.md` painting section (one sentence: scrolled views move pixels on the card). `ui.md` Code map unchanged unless a file is added. Delete this plan in the commit.

## Open
OPEN_QUESTIONS "GUI flicker (16.28)", Expose after a scroll.
