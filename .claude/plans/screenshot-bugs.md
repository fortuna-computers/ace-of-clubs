# Plan: bugs seen while taking the screenshots (16.72, 18.16.8, 18.19.1, 18.20.1, 18.16.9)

Five independent S tasks, one tested commit each, in this order. Delete this file and
`mail-demo-imapd.py` with the last one. Found 2026-12-21 while making `img/`. Line numbers are
of commit 4286bbb7.

## 16.72 `sdk/ace.mk`: `make` crashes with `ACE_USES`

**Cause (reproduced, fix tried in a copy).** `ace_lib_closure_step` recurses on
`$(if $(1),...)`. When the list is used up, `$(1)` is a space, which `$(if)` takes as true
(it strips only before expanding), so GNU make 4.4.1 recurses until it segfaults (exit 139).
Every value tried crashed: `wm`, `ui`, `uiview`, `uiview z image`. No test uses `ACE_USES` with make:
`test/examples/check.py` links the static sources, `sdk/example` and `test/sdk-libvar` use no
SDK library.

1. `ace_lib_closure_step = $(if $(strip $(1)),...`. With it `wm` gives `libwm.so.1`, and
   `uiview z image` gives uiview, z, image, ui, wm, each once.
2. Test: a small program with `ACE_USES = ui` (which brings `wm`) under `test/`, built by
   `test-sdk` in `kernel/Makefile` (next to `sdk-libvar`, `:185`); check that `readelf -d`
   names both libraries, or that the build passes if `readelf` is awkward there. It must fail
   without the fix.
3. CMake's recipe has its own closure: build the same program with it and compare, as
   `sdk/example` does, if that takes only a few lines.
4. Docs: none (`doc/developer/shared-libraries.md` already describes what should happen).

## 18.16.8 Mail and Usenet: a stray `\` after the last header line

**Cause.** Every header line ends in `\` + newline (a Markdown hard break). After the last line
of the paragraph CommonMark prints the backslash: `programs/wm/mail/body.c:306` (headers) and
`:330` (attachments), `programs/wm/usenet/article.c:400` (headers) and `:406` (attachments).

1. Write the break **between** lines: before each line except the first one written (a header
   may be missing, so "first" means first written, not index 0). The attachments line is one
   more line of the same block. The blank line and `---` after it stay.
2. Check that `body_html_head` (HTML mail) has no such problem; it writes HTML, so probably not.
3. Host tests: `mail/test/test_body.c` and `usenet/test/test_article.c`. The last header has no
   `\`, the earlier ones do; with attachments, the last header has it and the attachments line
   does not; one header only; attachments only (mail, `hdrs` NULL). The existing checks of
   `**Subject:** ...\\\n` (`test_article.c`, and `test_body.c` if Subject is last there) assert
   the bug: change them.
4. Docs: none.

## 18.19.1 New windows open partly off the screen

Decision: modules/apps/gui.md "New windows are moved to fit the screen (18.19.1)".

**Cause.** The card's cascade starts at x = y = 24 and returns there when a window does not fit
(`~/prj/fortuna-graphics-card/src/gui/windows.c:441-455`), so a window more than 616 wide
or 456 high runs off the screen. Seen: 12 programs, cut at the right; `ide` also at the bottom.
Most already limit themselves to the screen minus 16 x 64 (`news.c:826-833` and others);
`ftpwin` (760 wide, `ftpwin.c:37`) and `frotz` (640 plus the frame, `frotz/zui.c:19`) do not.

1. `wm_states.c/.h`: a pure `wm_rect wm_fit(wm_rect outer, wm_rect work)`: moves `outer` left
   and up just enough to end inside `work`, never past its left or top edge; the size is kept.
   Beside `wm_center_over`, tested in `test_wm_states.c`: fits already (unchanged), too far
   right, too far down, both, wider than the work area (x = its left), higher (y = its top).
2. `win_configured` (`wm_windows.c:849`) is called for the card's placement **and** for drags
   by hand. Fit only the first: while the geometry is unknown (`w->outer.w == 0`, set in
   `win_create`, `:708`), the window is normal and not a popup. Fold it with the below-the-bar
   and even-x fixes so the card gets one `fc_configure_window`. Fit first, then even x: rounding
   must not push it off again. A window on a hidden desktop is moved off screen after that, as
   today.
3. `ftpwin.c` `build()` and `frotz/zui.c` `zui_open()`: the same limit as `news.c:826-833`, and
   use `w`, `h` instead of `WIN_W`, `WIN_H` in the layout (`ftpwin.c:1481-1482`, `:1522`;
   `zui.c:218`). Frotz gets 78 columns instead of 80; the story reads the size from the widget.
4. Tests: host as above; board `wm.t`, `ftpwin.t`, `frotz.t`, `ide.t` still pass. If `wm list`
   prints the geometry, add a check to `wm.t` that a wide window's right edge is on screen.
   Hand check (COVERAGE): open `ide`, `news`, `ftpwin`, `frotz`: the close box is visible;
   dragging a window partly off the screen still works.
5. Docs: `doc/developer/gui/wm-client.md` (WM_PLACE_AUTO, `:100`),
   `doc/user/apps/gui/frotz.md` and `ftpwin.md` if they state a size.

## 18.20.1 `i2c scan` lists devices that aren't there

Decision: modules/kernel/drivers.md "I2C scan by majority (18.20.1)".

**Known.** Three GUI scans in half an hour showed 3d 68 75, then 0c 3b 3d 5b 5d 68, then
0a 68 76; only 68 (the clock) is real. `i2c_master_probe` returns ESP_OK for any
ending other than a NACK or a timeout (`i2c_master.c:1410-1415`, IDF v6.1.1), so a disturbed
probe may count as a device. That is the likely cause, not measured. `i2c.t:8` also misses
68 now and then.

1. **Measure first** (board, `TEST.lock`): `i2c scan` 20 times with Wi-Fi on and 20 with it off;
   count each address. Write the counts in the commit message.
   **Stop and report to Andre** if one phantom address shows in more than half of the scans:
   that points to the wiring, and voting would hide it.
2. `proc_ace_i2c_scan` (`kernel/proc/proc_ace_i2c.c:55`): probe each address up to 5 times and
   list it when 3 succeed; stop early at 3 successes or 3 failures. `i2c_probe` and its other
   caller (`ds1307.c:21`) stay as they are. Names for the two numbers, and a comment saying why.
3. A stuck bus: a timed-out probe costs up to 100 ms (`i2c_probe` retries once), so 3 failures
   per address is 3 times today's worst case, on `i2cgui`'s UI thread. `i2c_probe` hides the
   timeout as NOT_FOUND; measure one scan's time, normal and with SDA held low only if that is
   easy. Update OPEN_QUESTIONS "I2C GUI scan on the UI thread" with the new cost.
4. Repeat the 40 scans. Goal: only 68, in every scan. `i2c.t`: if clean, check the whole
   output (`68` alone) and drop the comment about phantoms.
5. Docs, only if the scans are clean: remove the phantom notes in `doc/user/oddities.md`,
   `doc/user/troubleshooting.md`, `doc/user/apps/shell/i2c.md`, `doc/user/apps/gui/i2cgui.md`;
   say in `doc/developer/ace/ace-i2c.md` how the scan decides. STATUS "Seen, not fixed" too.

## 18.16.9 Mail: a message stuck on "Loading..." (investigation, at most 1 hour)

**Seen once**, with a modified build of `mail` against the demo server: empty cache, first sync
of 6 messages, a click on the newest one. The server got `UID FETCH 0 (BODYSTRUCTURE)`
instead of 6. The pane stayed on "Loading...": the result's uid (0) is not `app.shown`, so
`on_result` drops it without a word (`mail.c:728`). After a restart with the cache filled,
messages 5 and 6 opened.

**Ruled out.** `on_list` never submits uid 0 (`mail.c:1201` area); `mail_net.c` and
the IMAP library, built for the PC and run on the same sequence, asked for 6. So the job's uid
changed between `show_message` and the worker, on the board. Not excluded: my build, or a
stack overflow in the network thread or the UI.

1. Logging (stays if useful): `do_body` with `j->uid == 0` fails at once with a line on stderr
   and a status message.
2. Never silent: a BODY result for the open folder that failed with uid 0 must replace
   "Loading..." with an error. A late answer for another message must still be ignored (18.16.3).
3. Reproduce, up to 20 tries. Demo setup, never committed: in a scratch copy, `mail_conf_load`
   fills in `PC_ADDRESS:1143`, user `demo@example.com`, `mark_read` on; in `sdk/mail/mail_conn.c`
   `mconn_implicit_tls` returns true and `tls_up` returns 0 without TLS. Run
   `python3 .claude/plans/mail-demo-imapd.py PC_ADDRESS` on the PC. On the board, a scratch
   `HOME` with any `.mail-password`. Before each try delete `/sd/var/mail/demo@example.com`,
   never the other folder there (Andre's cache). The click is by hand (Andre), or ask him before
   building an input helper.
4. If it shows: print the uid at `show_message`, `net_submit` and the worker's copy to find where it
   changes; compare both threads' stack use (the proc log's "used N of M"). Fix by cause.
5. If not in 20 tries: keep steps 1 and 2, and add an OPEN_QUESTIONS entry "Mail asked for UID 0".
6. Tests: `mail.t` still passes. Docs: `doc/user/apps/gui/mail.md` only if a message is new.

## Open

- The numbers 3 of 5 (18.20.1): OPEN_QUESTIONS "I2C scan votes".
