# 8.18e-i: the e-mail client `mail` (window app)

## Goal
A window program to read and send mail, Gmail first, on `sdk/mail/` (8.18a-d, `doc/developer/mail.md`).
Decisions: mail.md "E-mail client (8.18)" (`.claude/modules/apps/mail.md`); they fix the
settings, cache format, window parts, actions and limits, so they are not repeated here.
Each subtask is one tested commit and adds its files to mail.md's Code map.

## Facts from the code
- UI: `sdk/ui/ui.h`: `ui_tree_new` (:817), `ui_list_new` (:671) with icons and columns
  (:719-734; no bold rows, so unread and flagged are a narrow marker column: "●", "★"),
  `ui_split_new` (:959), `ui_watch_fd` (:83), `ui_timer` (:89), `ui_file_dialog_run` (:1104).
  `ui_md` for the body (`sdk/ui/ui_md.h`; `ui_md_set_html` arrives with 14.3e, `web-html.md`).
- The network thread and pipe pattern is planned for `web` (14.3h, `web-browser.md`); if 14.3h
  is built first, copy its shape (request struct, result posted through a pipe watched with
  `ui_watch_fd`, Stop through a cancel fd).
- Settings: `ace_config_get/set` (`sdk/include/ace/config.h`); `$HOME` for the password file
  (as git's `.git-credentials`, `doc/user/apps/shell/git.md:72`).
- Start menu: `programs/etc/start.menu` (groups like `[Accessories]`; 14.3j adds "Web":
  put "Mail" next to it). Build: `programs/wm/<name>/` is picked up by `rom.cmake`; give the
  program a stack in `rom.cmake` (TLS handshakes run on the caller's stack: 16 KB like fetch,
  measure and record the peak; the network thread's stack is set by `thrd_create`'s attributes
  or the SDK default: check `doc/developer/posix/` for threads).

## 8.18e: header cache (S, Sonnet)
1. `programs/wm/mail/cache.[ch]`, pure file I/O: `cache_load(path, &c)`, `cache_save`,
   `cache_merge_headers` (new UIDs), `cache_set_flags`, `cache_drop_missing(uids)`,
   `cache_reset(uidvalidity)`, the 500 cap (oldest UIDs dropped). Path from user and the
   folder's raw name with `/` and unsafe bytes escaped (`%2F`). Tab-separated lines; tabs and
   line breaks in subjects replaced by spaces. Written to a temp file, then renamed.
2. Host test `programs/wm/mail/test/test_cache.c`: round trip, UIDVALIDITY change wipes,
   cap, flag update, a missing or corrupt file reads as empty (with a log line), escaping.
3. Create `programs/wm/mail/` with only `cache.[ch]` built into the test (the program comes in f).

## 8.18f: window, account, folders, list, reading (M-L, Opus)
1. `mail.c` (window, layout) and `net.c` (the thread: one `imap_t`, a queue of requests:
   open, list, select+sync, fetch structure+part; replies through a pipe). The UI never blocks.
2. Account dialog (first run, or the Account menu item): name, address, IMAP and SMTP
   `host:port` (Gmail pre-filled), App Password (masked). Saves `[mail]` and writes
   `$HOME/.mail-password` with mode 0600 if the file system keeps it. A short help line:
   "Gmail: make an App Password at myaccount.google.com/apppasswords (needs 2-Step Verification)".
3. Folder tree from LIST (`\Noselect` items greyed; INBOX first, then `[Gmail]` children).
4. Folder open: show the cache at once, then sync in the thread (SELECT; UIDVALIDITY check;
   headers for UIDs above the cached top, at most 50 on the first load; flags for the cached
   window; `UID SEARCH` to drop expunged ones), update list and cache.
5. Reading pane: structure, then the part to show (text/plain preferred; HTML-only: tag-stripped
   with `mime_strip_html`), decoded and converted to UTF-8, `ui_md_set_text` as plain text
   (no Markdown interpretation: check ui_md has a plain mode, else escape). A header block on
   top: From, To, Cc, Date, Subject.
6. Status line: "Connecting...", errors from `imap_error` (wrong password names the App
   Password), "offline: showing cached headers". Refresh (F5) and the `[mail] check` timer.
7. Start menu "Mail"; `rom.cmake` stack; page `doc/user/apps/gui/mail.md` (setup with Gmail,
   the window, the settings) and `doc/user/configuration.md` `[mail]`.
8. Tests: `make test`, `make`; hand checks in `.claude/COVERAGE.md` "Checks by hand": first-run
   dialog, wrong password message, INBOX list, reopen from the cache with Wi-Fi off, a plain
   and an HTML-only message.

## 8.18g: actions (M, Sonnet)
1. Opening a message sets `\Seen` (`imap_store_flags`, after the body is shown; the cache too).
2. Menu and keys: Mark unread, Flag/Unflag, Delete (Del; to the folder LIST marks `\Trash`,
   Gmail's `[Gmail]/Trash`; in Trash itself: `\Deleted` + EXPUNGE after a confirm).
3. "Load more": the 50 UIDs below the lowest listed (`UID SEARCH` once per folder open).
4. Attachments: a line per non-body part (name, size); Save... opens the file dialog and
   streams the part through `mime_b64_decode`/`mime_qp_decode` to the file, with progress in
   the status line and Stop.
5. Docs: the actions in `doc/user/apps/gui/mail.md`. Tests: `make`; COVERAGE hand checks
   (flag shows on gmail.com, delete lands in Trash, attachment saved intact: compare `md5sum`).

## 8.18h: compose (M, Opus)
1. `compose_win.c`: a second window with To, Cc, Subject fields, a `ui_area` body, an
   attachment list with Add/Remove (file dialog), Send and Cancel. New (Ctrl+N), Reply
   (Ctrl+R), Reply all, Forward (Ctrl+F; attachments of the original not re-attached in v1:
   say so in the page) using `compose_reply_quote`/`compose_forward`.
2. Send on the network thread with `smtp_send` (its own connection); the window stays open
   with the error on failure, closes on success. Cancel with a non-empty body asks first.
3. Docs and COVERAGE hand checks: send to self with a UTF-8 subject and an attachment; reply
   threads in Gmail (In-Reply-To/References).

## 8.18i: HTML bodies (S, Sonnet; after 14.3e)
1. An HTML part (preferred over text/plain in multipart/alternative) goes to `ui_md_set_html`
   with its MIME charset. Links open in `web` (spawn `/sys/wm/web <url>`) if 14.3h is done,
   else are shown only. Remote images are never fetched (alt text only, as web does).
2. Docs and a COVERAGE hand check with a newsletter-style message.

## Open
- Unread/flag shown as a marker column, since `ui_list` has no bold rows.
