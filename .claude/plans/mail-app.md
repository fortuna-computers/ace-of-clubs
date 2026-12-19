# Plan: the e-mail window (17.4c1-c3)

Goal: the GUI client `mail` (`programs/wm/mail/`, `/sys/wm/mail`) on `sdk/mail/` (17.4a-b):
reading, in c1-c3. Composing and drafts are `mail-compose.md` (17.4c4-c5). Needs 17.4a and
17.3d1 (`ui_view_set_html`); c2 also needs 17.6c (images in the view, done).

Decisions: `modules/apps/mail.md` "E-mail (17.4)" (keys, defaults, archive rule, images).
The 8.18 program is a reference only: `git show 48b938a^:programs/wm/mail/<file>` (and its
plan, `git show 48b938a^:.claude/plans/mail-app.md`). Patterns to copy from today's tree:
`programs/wm/gopherwin/` (job thread, pipe, `ui_watch_fd`, `ui_view` with `UI_IMAGE`) and
`programs/wm/ftpwin/` (menus, status line, dialogs). Docs: `doc/user/apps/gui/mail.md` (new,
written over c1-c5), `doc/README.md` and `doc/user/apps/gui/README.md` if it lists apps.

## 17.4c1: window, Options, folders and the message list. Effort M.

1. Restore `programs/wm/mail/cache.[ch]` and `test/test_cache.c` (`git checkout 48b938a^ --`),
   host test block `test_cache` (from `git show 48b938a -- test/host.mk`).
2. `mail_conf.[ch]` (plain C, host-tested): the `[mail]` keys with their defaults (a table:
   key, kind, default), read with `ace_config_get`, written with `ace_config_set`; the password
   file `$HOME/.mail-password` and the signature file `$HOME/.mail-signature` (read whole;
   written through a temp file and rename; password file mode 0600 if the FS has modes).
   `host:port` parse with the default port (993 IMAP, 465 SMTP). Tests: defaults, bad numbers
   fall back to the default with a line on stderr, port parse, missing files.
3. `mail_net.[ch]`: one C11 thread owns the `imap_t` (opened on the first job, kept, reopened
   after an EIO), a job queue in, a result queue out, one byte on a pipe per result (as 8.18's
   `net.h`, whose job list is the model). Jobs in c1: `FOLDERS` (LIST), `SYNC` (SELECT, headers
   above the cache's top UID, or the newest `page` when nothing is cached, flags of the cached
   ones, UIDs gone), `MORE` (the `page` older ones), `TEST` (open IMAP, log in, log out; SMTP is not
   tested: `smtp_send` has no login-only mode and none is added, the first send shows SMTP
   errors). Cancel: a cancel pipe given to
   `mail_conn` (the library supports one).
4. `mail.c`: the window (resizable; start 620x400 or the screen's size if smaller).
   - Menus: **Mail** (Refresh F5, Options..., Quit), **Message** (filled in c2/c3), **View**
     (Prefer HTML toggle = the `html` key).
   - A `ui_split`: folder `ui_tree` on the left (folder hierarchy by the LIST delimiter,
     special-use folders first: INBOX, Drafts, Sent, Archive/All, Trash, Junk, then the rest
     A-Z), on the right a second `ui_split` with the message `ui_list` (columns: mark, From,
     Subject, Date; mark `*` unread, `!` flagged, as 8.18) over the reading `ui_view`.
   - A status line under it ("Syncing INBOX...", "12 new", errors from `imap_error`).
   - "Load older messages" as the list's last row when the server has more.
   - The `check` timer: a SYNC of the open folder every `check` minutes (0: none).
5. Options dialog (`mail_options.c`): fields IMAP server, SMTP server, user, name,
   password (`ui_field_set_password`), check minutes, messages per load; check boxes Prefer
   HTML, Load remote images, Mark read on open, Save a copy in Sent, Confirm Delete; a
   signature `ui_area`; buttons **Test connection** (runs `TEST` on the thread; result in the
   dialog), OK, Cancel. OK checks the values (port 1-65535, numbers in range), names what is
   wrong, saves, and resyncs if the servers or user changed (the cache path changes with
   the user). On the first run (no `mail.user`) it opens with `imap.gmail.com:993`,
   `smtp.gmail.com:465` and a line saying Gmail needs an App Password.
6. Build: `rom.cmake` `program_sources_mail ${ACE_UI_VIEW} ${ACE_MAIL}` (REMOVE_DUPLICATES),
   stack 32768 with a "measure" comment; Start menu `[Internet]` `Mail = /sys/wm/mail`
   (after Gopher) in `programs/etc/start.menu`.
7. Board test `test/board/mail.t` (like `gopherwin.t`): starts with no `[mail]` keys, the
   Options dialog opens; Cancel leaves the window empty with "No account: Mail >
   Options..." in the status line; with keys set to an unreachable server the window shows and the status line has the error. No real server.
8. Docs: `doc/user/apps/gui/mail.md` (window, Options, Gmail App Password steps), linked from
   `doc/README.md`. mail.md Code map: the program's files.

## 17.4c2: reading. Effort M.

1. Restore `programs/wm/mail/body.[ch]` and `test/test_body.c`. Change: `body_pick` returns
   both the text/plain and the text/html part (either may be NULL) and the app picks by the
   `html` key; `body_render` stays for plain text (rename nothing else). HTML goes to
   `ui_view_set_html(view, bytes, len, part_charset)` after the transfer decoding only
   (`ui_view` converts the charset). Above it, a header block (From, To, Cc, Date, Subject):
   for HTML as a few `ui_label`s over the view, or as an HTML fragment prefixed to the body:
   pick the simpler one that keeps the page's own charset right, and note it.
2. Job `BODY` (BODYSTRUCTURE, header fields, the chosen text part); `PART` (one part by
   section, whole into memory up to 1 MB: for images).
3. Images: on `UI_IMAGE`, `src` `cid:<id>` -> the part whose Content-ID matches -> `PART` ->
   `img_convert` -> `ui_view_set_image`; no match or a failed decode -> `ui_view_image_failed`.
   `http:`/`https:` -> only with `remote_images` or after the "Load images" bar was clicked
   (a one-line bar over the view, shown when the message asked for a remote image; click =
   re-render the message with remote images allowed): fetched with `sdk/http`'s client on the
   mail thread (`ACE_HTTP` in `program_sources_mail`), at most 1 MB each.
4. Mark read on open (the `mark_read` key): add `\Seen` with the body fetch (BODY.PEEK keeps
   it off otherwise); the list's mark updates at once.
5. Attachments: a row under the header block listing each attachment (name, size); Message >
   Save attachment... (file dialog) streams it with `body_stream_*` to the file (job `SAVE`,
   progress in the status line, Stop). As 8.18, an attachment is a leaf that is not the shown
   text and has a name, is `attachment`, or is not `text/*`.
6. Tests: `test_body.c` for the two-part pick and the cid lookup helper (put the Content-ID
   match in `body.c`: `body_find_cid(root, "cid:x@y")`, angle brackets and case per RFC 2392).
   Sample: `test/data` or the host test holds a newsletter-like multipart/related message
   with an inline image. Board: `mail.t` unchanged (no server).
7. Docs: `mail.md` user page (reading, images bar, attachments).

## 17.4c3: actions. Effort M.

1. Jobs: `FLAGS` (add/remove `\Seen`, `\Flagged`), `MOVE` (to a raw folder name), `DELETE`
   (to Trash, or expunge when there is none, after a confirm), as 8.18 (`imap_move`,
   `imap_delete`).
2. Message menu and keys: Mark unread (Ctrl+U), Flag (Ctrl+L), Archive (A), Move to...
   (Ctrl+M), Delete (Del; confirm box when `confirm_delete`). Changes show at once in the
   list and cache; a failure says so in the status line and the next SYNC restores the
   server's state (8.18 rule). Check the shortcuts against the WM's (gui.md) first.
3. Folder roles in `mail_folders.[ch]` (plain C, host-tested): from the LIST result pick
   Trash (`\Trash`, else `[Gmail]/Trash`, `Trash`, `INBOX.Trash`), Archive (`\Archive`, else
   `\All`, else `Archive`), Drafts (`\Drafts`, else `Drafts`, `INBOX.Drafts`), Sent (`\Sent`,
   else `Sent`, `INBOX.Sent`). Archive with no folder: the command is disabled, the status line
   says "No archive folder on this server". Archive or Move in the Archive folder itself is
   disabled. Tests: Gmail's LIST, Dovecot-like `INBOX.` names, no special-use at all.
4. Move to... dialog: the folder tree (the same model as the window's, `\Noselect` folders
   shown but not choosable), OK/Cancel.
5. After a move or delete, the next message in the list is selected and shown.
6. Docs: `mail.md` user page (actions and shortcuts).
