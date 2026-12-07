# Prompt for the graphics card project: clip rectangle in GUI mode

Paste into a session in `~/prj/fortuna-graphics-card`. Written 2026-12-07 for
Fortuna 7's task 9.2.1 (DECISIONS "Widget clipping (9.2.1)"). Delete this file
once the card has the command.

---

Fortuna 7 (the host, ~/prj/fortuna-7) is planning its widget library (task 9.2).
Widgets are drawn by the library inside a window's client part, and each widget
must not paint outside its own rectangle (a long label, a list row, a child
partly outside its group box, a text line half scrolled out). Today the card
clips only to the target part's visible area, and the text command can't draw
half a glyph, so the host can't clip text exactly. We need a clip rectangle in
GUI mode.

Request: a new GUI-mode command "Set clip" (proposed opcode 0x9A), with the
fortuna_client function fc_set_clip(buf, max, x, y, w, h).

Proposed behavior (adjust if something fits the card better, and tell me why):
- Parameters: x, y (signed 16 bits), width, height (unsigned 16 bits), in the
  current target part's coordinates (as set by 0x94).
- From then on, drawing commands 0x20-0x2B into that target are clipped to the
  intersection of this rectangle and the part's visible area (what the card
  clips to today). Half glyphs, image and raw-pixel edges are cut at the pixel.
  0x20 Clear fills only that intersection.
- Width or height 0: nothing is drawn until the clip changes.
- Set target (0x94) always resets the clip to "none" (the whole part). That is
  also how the host clears it: the window manager interleaves clients' drawing
  behind its own set_target, so a client's clip must never leak into another
  client's or the WM's drawing. A mode switch, and destroying the target window,
  reset it too.
- Exposes, hit-testing and the window table are unaffected.
- In graphics mode (whole screen as window 0), if cheap, the same command clips
  drawing on the screen; otherwise drop and log it there like other GUI commands.
- Document it in doc/protocol.md (table and rules), doc/modules/gui.md, and the
  client header comment; tests following this project's conventions (clip on
  each drawing command, text cut mid-glyph, intersection with a covered window,
  reset by set target, width 0).

Related, only if you think it is small (otherwise just tell me): Scroll (0x2E)
is dropped in GUI mode until a window-aware version exists. The widget library
would use it for list boxes and text areas, scrolling within the clip rectangle
and exposing (or letting the host redraw) the uncovered strip. Say what it
would take; don't build it in this task unless it falls out naturally.
