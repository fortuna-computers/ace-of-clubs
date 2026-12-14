# Prompt for the graphics card project: keyboard layout from the host

Paste into a session in `~/prj/fortuna-graphics-card`. Written 2026-12-14 for
Fortuna 7's task 9.4f-c (Input page; DECISIONS "Settings app (9.4f)").
Replaces the 2026-12-08 prompt (`git show 3ff2db9:doc/card-prompts/card-input-settings.md`),
narrowed to the layout by Andre. Delete this file once the card has the change
and 9.4f-c is planned.

---

Fortuna 7 (the host, `~/prj/fortuna-7`) is building an **Input** page in its Settings app (its task 9.4f-c). The page lets the user choose the keyboard layout. The host keeps the choice in its own config and sends it to the card at start-up and whenever the user changes it. Today the layout can only be chosen in the card's setup menu (Ctrl+F12), and the host has no command for it. Please add the following, raise the protocol version from 6 to 7, and document it in `doc/protocol.md` and the client library header. Add tests in this project's usual style.

- **List layouts:** a query that returns the layouts the card has, as short names (e.g. "us", "br") with their index.
- **Get layout:** a query that returns the current layout's index.
- **Set layout:** a command that sets the layout by index. It takes effect at once, in terminal, graphics and GUI modes. A held dead key or partial compose state is dropped.
  - An out-of-range index is rejected the way the protocol rejects other bad arguments. Say how.
  - Your call: does a layout set by the host also get saved on the card (so the setup menu and a card-only boot see it), or stay in RAM? Tell us which. The host will resend it at start either way.

Out of scope: double-click timing, pointer speed and key repeat stay as they are.

Pico flashing was failing at your last session (STATUS). If it still fails, build and test on the emulator and host tests, and tell us what was not checked on the Pico.

Reply with:
- the commands as built (opcodes, byte layouts, the replies to the queries, how errors are reported);
- the new protocol version;
- whether the layout persists on the card;
- anything you changed from this request, and why.

Fortuna 7 will then plan the Input page from that reply.
