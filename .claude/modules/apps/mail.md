# E-mail (task 17.4)

A GUI e-mail client `mail` (`programs/wm/mail/`, `/sys/wm/mail`, Start menu `[Internet]` "Mail") on
the SDK mail library `sdk/mail/` (MIME, IMAP, SMTP, the message composer). The library is brought back
from 8.18 (removed in 48b938a; read the old files with `git show 48b938a^:<path>`); the program
is written fresh. Behavior: `doc/developer/lib-mail.md` (the library), `doc/user/apps/gui/mail.md` (the
program). Plans: `mail-lib.md` (17.4a-b), `mail-app.md` (17.4c1-c3), `mail-compose.md` (17.4c4-c5).

## Code map
- `sdk/mail/mime.[ch]`: MIME headers, bodies, charsets, parts (pure).
- `sdk/mail/imap_parse.[ch]`: IMAP response parser (pure); `imap_resp_t` keeps a status code's two numbers (`code_num`, `code_num2`: `[APPENDUID validity uid]`).
- `sdk/mail/mail_conn.[ch]`: TCP/TLS/STARTTLS connection with timeout and cancel fd, line and literal reads.
- `sdk/mail/imap.[ch]`: the IMAP client (`imap_open` ... `imap_append`, `imap_noop`).
- `sdk/mail/smtp.[ch]`: the SMTP client (`smtp_send`, one message per connection).
- `sdk/mail/nntp.[ch]` (17.20a): the NNTP client for `usenet` (`nntp_open` ... `nntp_post`, `nntp_over_parse`); port 563 is implicit TLS in `mconn_implicit_tls`.
- `sdk/mail/compose.[ch]`: the message builder (`compose_build`: files and in-memory `parts`, `draft`, given `message_id`), address lists, reply and forward text.
- `sdk/mail/test/test_mime.c`, `test_imap_parse.c`, `test_imap.c`, `test_smtp.c`, `test_nntp.c`, `test_compose.c` (fake server thread; `sdk/http/test/include` for the TLS stub): host tests (`test/host.mk`).
- `ACE_MAIL` in `sdk/ace.mk` and `sdk/ace-program.cmake` (mime.c, imap_parse.c, mail_conn.c, imap.c, smtp.c, compose.c, nntp.c, `ACE_UTIL_B64`, `ACE_UTIL_NET`). `mail` uses it.
- `sdk/util/b64.[ch]`, `ACE_UTIL_B64`: base64, shared with ssh (`programs/sh/ssh/fingerprint.[ch]` holds the fingerprint).
- `programs/wm/mail/` (17.4c1): `mail.c` (window, menus, folder tree, list, status line, timer), `mail_conf.[ch]` (the `[mail]` keys, password and signature files), `mail_net.[ch]` (the IMAP thread: job and result queues, pipe), `mail_options.[ch]` (the Options dialog), `mail_folders.[ch]` (folder order and roles: `folders_find_role`), `mail_move.[ch]` (17.4c3: the Move to... dialog; the FLAGS, MOVE and DELETE jobs are in `mail_net.c`, the actions in `mail.c`), `mail_date.[ch]`, `cache.[ch]` (header cache), `body.[ch]` (17.4c2: part pick, decoding, header block as Markdown or an ASCII HTML fragment, attachments, `cid:` lookup; the BODY, PART and SAVE jobs are in `mail_net.c`, the reading pane in `mail.c`); host tests `test/test_cache.c`, `test_body.c`, `test_mail_conf.c`, `test_mail_util.c`; board test `test/board/mail.t`.
- `programs/wm/mail/` (17.4c4): `mail_reply.[ch]` (pure: reply recipients, subject, threading headers, the texts a new message, reply and forward start with; host test `test/test_mail_reply.c`), `mail_compose.[ch]` (the Compose window: fields, attachment list, Send; builds a `net_send_t` for the SEND job), `body_text` in `body.c` (text of an HTML or text part); the SEND and ATTACH jobs are in `mail_net.c` (SEND builds with `compose_build`, `smtp_send`, then Sent copy and `\Answered` on the IMAP connection), the menu items and the reply/forward actions in `mail.c`.
- `programs/wm/mail/` (17.4c5): `mail_draft.[ch]` (pure: `draft_read` of a draft's header, `draft_stale` which old copies to delete; host test `test/test_mail_draft.c`), the DRAFT job and the draft deletion after a SEND in `mail_net.c` (`drop_old_draft`), Save draft and the Save/Discard/Cancel close in `mail_compose.c`, Enter on a Drafts message (`open_draft`) in `mail.c`.

## Decisions

- **2026-12-18, E-mail (17.4).** (Andre, planning interview.) The old client was removed with nothing
  wrong in it (DECISIONS "Web browser and e-mail client removed"); Andre wants more control over its
  options and features.
  - **The library comes back as it was** (`git show 48b938a^:sdk/mail/...`, API and host tests
    unchanged; its as-built rules are in `git show 48b938a^:.claude/modules/apps/mail.md`, "8.18a-g
    as built"), plus `imap_append` for drafts. `b64` moves to `sdk/util/` again (as 8.18a did).
    Why: it was host-tested and worked; only the app is redone.
  - **Still valid from 8.18:** Gmail first (`imap.gmail.com:993`, `smtp.gmail.com:465`), App Password
    login (no OAuth2), IMAP4rev1 subset and no IDLE, one account, a header cache on /sd
    (`/sd/var/mail/<user>/<folder>.idx`, 500 per folder, format `MAILIDX1`), bodies fetched on demand
    (BODYSTRUCTURE, then only the parts needed; 1 MB per part), attachments up to 6 MB, one IMAP
    connection kept open on a network thread that talks to the UI through a pipe.
  - **The app's own Options dialog** (Mail > Options..., opened on the first run with Gmail
    pre-filled), not a Settings app page: the signature and a Test connection button belong next to
    the app, and Settings' pages are system-wide. Test connection checks the IMAP login only
    (the SMTP client has no login-only mode; the first send shows SMTP errors). Keys `[mail]`: `imap`, `smtp` (`host:port`), `user`,
    `name`, `check` (minutes, 0 = off, default 5), `page` (messages per load, default 50), `html`
    (prefer HTML, default yes), `remote_images` (default no), `mark_read` (on open, default yes),
    `sent_copy` (APPEND to Sent after sending, default no: Gmail keeps its own), `confirm_delete`
    (default yes). Password in `$HOME/.mail-password` (one line), signature in
    `$HOME/.mail-signature` (any lines): never in `system.conf`, which `config` lists.
  - **Reading:** HTML parts through `ui_view_set_html` (17.3) when `html` is yes and the message has
    one, else text/plain escaped as Markdown. `cid:` images are answered from the message's own parts
    (`UI_IMAGE` -> fetch part -> `img_convert` -> `ui_view_set_image`). Remote `http(s)` images load
    only with `remote_images` or after the user clicks the message's "Load images" bar (privacy:
    tracking pixels).
  - **Actions:** mark read on open (option), Mark unread, Flag, Delete (to Trash; confirm option),
    **Archive**, **Move to...** (a dialog with the folder tree; drag onto a folder is later).
    Archive = move to the LIST `\Archive` folder, else `\All` (Gmail's `[Gmail]/All Mail`: leaving
    INBOX is Gmail's archive), else a folder named `Archive`; none: the command is disabled and the
    status line says why.
  - **Compose:** a second, non-modal window of the same process (reading goes on), one at a time.
    Plain-text UTF-8 only. Reply and Reply all put the cursor above the quote, the signature
    (after a `-- ` line) between the text and the quote; Forward quotes inline and keeps the
    original's attachments.
  - **Drafts on the server:** APPEND to the `\Drafts` folder with `\Draft` (so a phone sees them),
    on Save draft (Ctrl+S) or the save prompt when the window closes with changes; no autosave.
    Saving again appends the new copy, then deletes the old one. Opening a message in Drafts opens
    it in Compose; sending deletes the draft.
  - **Charsets:** `sdk/mail` keeps its own decoder (text/plain and headers); `ui_view_set_html` takes
    the part's charset itself. Why not share 17.3c's: `html_tok` is private to `sdk/ui`, and the
    mail library must not depend on the widget library.
  - **Tests:** host tests with fake IMAP/SMTP servers (as 8.18); the board test opens the window and
    the dialogs only; real Gmail is a check by hand.
  - **Not in 17.4:** a CLI, several accounts, OAuth2, IDLE, search, an address book, HTML compose,
    drag to a folder.
- **2026-12-20, Test connection drops the main connection (18.16.2).** (Andre.) Options > Test connection closes the app's IMAP connection before logging in with the dialog's fields, and the next job reconnects. Why: the test failed while the app itself connected; the only difference is that the test opened a second connection beside the main one, which costs a second TLS session (8 in the system then), fds, and memory. Not reproduced; testing on the main connection when the fields are unchanged was the other option, turned down as more code for the same effect.
