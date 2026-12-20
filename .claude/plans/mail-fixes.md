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

1. Reproduce with the real account: the dialog's result text, plus stderr (`mail 2>/sd/mail.log`).
2. Candidates: the network thread busy with the folder check started at open (`net_submit`
   refuses: the message says so, see which text shows); `options_test_done` never called
   because the dialog runs its own loop and the result is read only by the main window's
   handler (`mail.c:708` area); the test job using fields read before the password field is
   filled (`read_fields`); a TLS/IMAP difference in the `NJ_TEST` path vs the normal login
   (`mail_net.c`).
3. Fix by cause. Test: board `mail.t` has the Options dialog cases (`mail.t:20-59`): add one
   against the test server if `mail.t` uses one (check), else a hand check.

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
