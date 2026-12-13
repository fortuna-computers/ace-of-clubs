# Prompt for the graphics card project: double click on a move zone

Paste into a session in `~/prj/fortuna-graphics-card`. Written 2026-12-08 for
Fortuna 7's task 9.2.15b (DECISIONS "Double-click (9.2.15)"). Delete this file
once the card has the change.

---

Fortuna 7 (the host, ~/prj/fortuna-7) wants the usual "double-click the title bar
to maximize". The window manager makes each title bar a move zone (0x97, action 1),
and today a press there starts the card's drag and sends nothing, so the WM can't
see a double click. This is your OPEN_QUESTIONS entry "Double click on a move zone
(title bar)"; we'd like its proposed fix.

Request:
- A press of the left button on a move zone that comes within the double-click
  limits (400 ms, 4 px, same window) of the previous press on that window's move
  zone is sent as an ordinary mouse-button event (type 1) on the **frame** part,
  with flags bit 5 (double click) set, in frame coordinates, and **does not start
  a drag**. Its release is sent too (type 1, frame part).
- So the first press on a move zone now counts for the double-click timer
  (even though it is kept and starts a drag as today). A first press that became
  a real drag (the window moved) should not count: a quick move-then-click must not
  read as a double click.
- Unchanged: resize zones and frame buttons (type 8) are never marked; the third
  press counts as a first again; motion during the second press is not a drag.
- Protocol version +1 (info query), documented in doc/protocol.md § Events (the
  double-click rules), doc/modules for the input/drag module, and the client
  header comment. Tests following this project's conventions: double click on a
  move zone (event, no drag), slow second press (drags), first press that dragged
  (second press drags), resize zone (never marked), different window.
- Adjust if something fits the card better, and tell me why.
