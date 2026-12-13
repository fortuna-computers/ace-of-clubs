# Prompt for the graphics card project: input settings from the host

Paste into a session in `~/prj/fortuna-graphics-card`. Written 2026-12-08 for
Fortuna 7's task 9.4f-c (an Input page in its Settings app; DECISIONS
"Settings app (9.4f)"). Delete this file once the card has the change and
9.4f-c is planned.

---

Fortuna 7 (the host, ~/prj/fortuna-7) is building a Settings app in its window
manager and wants an **Input** page. Today the card does keyboard-layout
translation and double-click detection itself (400 ms, 4 px, fixed), and the
layout is chosen only in the card's setup menu (Ctrl+F12). The host has no
command for any of it. We'd like commands so the host can own these settings
(it stores them in its own config and sends them to the card at start-up and
when the user changes them).

Request (please tell us what's feasible and propose the byte layouts):
- **Keyboard layout**: list the layouts the card has (names, e.g. "us",
  "br"), read the current one, set one by name or index. Applied at once, in
  terminal and GUI modes. Should a host-set layout also be saved on the card,
  or stay in RAM (the host resends it at start)? Your call; say which.
- **Double click**: set the interval (ms) and the distance (px), within
  limits you choose; defaults stay 400 ms / 4 px.
- **Pointer speed**: if the card scales mouse movement, a speed or
  acceleration setting; if it doesn't, say so and we'll drop it.
- **Key repeat**: does the card generate key repeat (typematic) itself? If
  so, delay and rate settings; if not, say so.
- Protocol version +1, documented in doc/protocol.md, the client library
  header, and tests in this project's conventions.

Reply with: the commands as built (opcodes and layouts), the new protocol
version, and anything you dropped and why. Fortuna 7 will then plan the Input
page (config keys, the WM sending them to the card).
