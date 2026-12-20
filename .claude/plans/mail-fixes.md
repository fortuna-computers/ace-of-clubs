# Plan: mail fixes (18.16.2, 18.16.3, 18.16.4, 18.16.5)

Four tasks, each its own commit. Delete this file with the last. 18.16.1 was not a bug (the
name and address come from `/sd/etc/system.conf`, `mail.name` and `mail.user`, saved by the
Options dialog; `config` shows where a setting comes from).

## Facts (checked)

- `programs/wm/mail/`: `mail.c` (window, main loop, results), `mail_net.c` (one network
  thread; `net_submit` fails when it is busy), `mail_options.c` (the Options dialog),
  `mail_compose.c` (New message), `body.c` (the shown part).
- Bodies: `show_body` (`mail.c:397-445`) sets the view when the result arrives
  (`mail.c:708`); until then the view keeps whatever it had (blank after a selection change).
- Test connection: `on_test` (`mail_options.c:44-70`) submits an `NJ_TEST` job and shows
  `Connecting...`; `options_test_done` (`:73-...`) shows the result, only while `d.testing`
  and the dialog lives.
- New message: `mail_compose.c:670-690` creates the window (height clamped to the screen
  minus 64) and the From label, To, Cc and Subject fields at `6 + ROW`... with height 0
  (`ui_field_new(..., 0)`).
- `doc/user/apps/gui/mail.md` is the user page; board test `test/board/mail.t`.

## 18.16.3 "Loading..." while a message loads

1. When a message is selected and its body job is submitted, set the view to a one-line
   Markdown `*Loading...*` (dim). `show_body` replaces it. A failed load shows the error
   there instead (if it doesn't already).
2. Make sure a late answer for a message no longer selected does not overwrite the view
   (check how results are matched to the selection today).
3. Test: `mail.t` can't see the view's text unless the program logs it; host test only if the
   selection/answer matching is pure. Hand check (COVERAGE).

## 18.16.2 "Test connection" fails although the app can connect

Decision: modules/apps/mail.md "Test connection drops the main connection (18.16.2)". Not
reproduced (the queue run of 2026-12-20 had no account; `.claude/QUEUE_REPORT.md` "18.16.2").
By reading: `do_test` (`mail_net.c:659`) opens a second IMAP+TLS connection while the main
one (`g.imap`) stays open; every other path is the same as `connect_ok` (`:62`).

1. `do_test`: call `drop_connection()` (`mail_net.c:54`) first, then test as today. The next
   job's `connect_ok` reconnects with the saved account (not the dialog's unsaved fields),
   and `select_ok` re-selects the folder (`g.selected` is cleared). Comment why: one
   connection per process at a time; the test briefly takes the app's place.
2. If `options_test_done`'s "Failed: ..." text could be empty or vague (`r->msg` from
   `imap_open`'s `why`), make sure it names the step that failed (connect, TLS, login), and
   write the same line to stderr (`mail: test: ...`), so a hand repro with `2>/sd/mail.log`
   says why.
3. Doc: `doc/user/apps/gui/mail.md`'s Options section: Test connection logs the app out
   of the server for a moment; it reconnects on the next action.
4. Tests: no server in `mail.t` (it runs without an account, `mail.t:2`), and `mail_net.c`
   needs the network, so no new automated test; run `mail.t` (must still pass). COVERAGE
   hand check: with a working account, open Options > Test connection -> "Connected"; then
   pick another folder and a message: the app reconnects and loads them.

## 18.16.4 New message shows no To, Cc or Subject fields

1. Reproduce and screenshot (`kernel/tools/screenshot.py -w`).
2. Candidates: the fields' height 0 is not turned into the font's height for `ui_field`
   (check `ui_field_new`'s doc in `ui.h`), the body editor or the toolbar laid over them,
   the window clamped smaller than the layout (`mail_compose.c:670-672`), or a resize handler
   that places the body from y = 0.
3. Fix by cause; if it is in `sdk/ui` (ui_field), fix there with a host test.
4. Hand check (COVERAGE): New message, Reply, Forward show the four header rows.

## 18.16.5 The app sometimes hangs completely, then closes

1. Reproduce: leave it open with periodic checks (`mail.check`), open many messages, big
   HTML ones, attachments. Log with timestamps (stderr to a file), watch `ps` for memory.
2. "Hangs then closes" matches the WM dropping a hung client (`WM_HUNG_MS 2000`,
   `programs/wm/wm/wm.h:38-39`): find what blocks the main thread for seconds (an HTML layout
   of a big message, a synchronous call, a lock shared with the network thread) or a crash
   (stack: check `program_stack_size_mail` in `kernel/main/rom.cmake`).
3. Fix by cause; if the WM's handling of hung clients is part of it, see 18.5.3 (do not fix it
   twice).
4. Test: a host or board test for the cause found; hand check (COVERAGE): an hour open with
   checks every 5 minutes.
