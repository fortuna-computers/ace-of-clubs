# Usenet newsreader (`/sys/wm/usenet`, task 17.20)

The GUI program `usenet` (`programs/wm/usenet/`, Start menu `[Internet]` "Usenet"): reads and posts
text articles of Usenet newsgroups over NNTP (RFC 3977), on the NNTP client `sdk/mail/nntp.[ch]`
(the mail library's third client, next to IMAP and SMTP; its Code map lines are in
`modules/apps/mail.md`). Behavior: `doc/user/apps/gui/usenet.md` (the program),
`doc/developer/lib-mail.md` (the NNTP functions). Plan (deleted after 17.20d): see git history of `plans/usenet.md`.

## Code map

(Extended by each 17.20 subtask.)

- `programs/wm/usenet/newsrc.[ch]` (17.20b): `$HOME/.newsrc` load/save (kept lines in place, `.tmp` + rename), ranges of read articles per group, subscribe, mark, unread count.
- `programs/wm/usenet/threads.[ch]` (17.20b): `threads_build` (parents from `References`, cycles broken, display order) and `threads_parse_date` (RFC 5322).
- `programs/wm/usenet/article.[ch]` (17.20b): `article_split`, `article_text` (first text/plain part, QP/base64, charset, yEnc/uuencode hidden), `article_render` (Markdown for `ui_view`; its own escape, blockquotes by depth).
- `programs/wm/usenet/post.[ch]` (17.20b): follow-up groups, subject (via `reply_subject` of `programs/wm/mail/mail_reply.c`, which the build of 17.20c must add) and References, quote and new-post texts.
- `programs/wm/usenet/usenet_conf.[ch]` (17.20c): `[usenet]` keys, `~/.usenet-password`, `~/.usenet-signature`; `host:port` is `mail_hostport` of `programs/wm/mail/mail_conf.c`.
- `programs/wm/usenet/usenet_net.[ch]` (17.20c): the network thread after `mail_net.c`: jobs COUNTS (GROUP of each subscribed group), LIST, GROUP (+OVER page), ARTICLE, TEST; one connection, reconnect once on EIO; answers through a pipe.
- `programs/wm/usenet/usenet_options.[ch]`, `usenet_sub.[ch]` (17.20c): the Options and Subscribe dialogs (results of TEST and LIST are handed to them by `usenet.c`); Subscribe is a `ui_tree` since 17.20e.
- `programs/wm/usenet/grouplist.[ch]` (17.20e): the server's group names: sort ('.' first), `$HOME/.newsgroups` load/save, the children of a branch, filtering, major hierarchies (17.20f). Host test `test_grouplist.c`.
- `programs/wm/usenet/usenet.c` (17.20c): the window (group list, `ui_tree` of threads, `ui_view`), menus, read marks. `rom.cmake` builds it with `mail_conf.c` and `mail_reply.c` of mail.
- `programs/wm/usenet/usenet_compose.[ch]` (17.20d): the article window (New post, Follow-up): groups (locked for a follow-up), subject, text; builds with `compose_build` (`newsgroups`) and posts with the NJ_POST job of `usenet_net.c`, which the network thread never repeats.
- `programs/wm/usenet/test/test_newsrc.c`, `test_threads.c`, `test_article.c`, `test_post.c`: host tests (`test/host.mk`).

## Decisions

- **2026-12-21, Usenet newsreader (17.20).** (Andre, planning interview.)
  - **Text discussion only:** no binaries. No yEnc/uuencode decoding and no attachments: a MIME
    article shows its first text/plain part and a line "[N attachments not shown]"; yEnc and
    uuencode blocks in a text body become "[binary data not shown]". Groups whose name contains
    `binaries` are hidden from the Subscribe dialog.
  - **Read and post** in 17.20: New post (to the current group) and Follow-up. A follow-up goes to
    the article's `Followup-To`, else its `Newsgroups`, and sets `References`; `Followup-To: poster`
    is refused with a status-line message (no reply by e-mail). Posting is disabled (status line
    says why) when the server greeted with 201.
  - **The NNTP client is `sdk/mail/nntp.[ch]`** in `ACE_MAIL`, on `mail_conn` (connection, TLS,
    timeout, cancel fd) and `mime` (headers, charsets, QP/base64). Why: it reuses what is there, with
    no new library for ~400 lines; turned down: private to the program (no reuse by a later CLI), a
    new `sdk/nntp/` (one more library entry). Port 563 joins 993 and 465 as implicit TLS in
    `mconn_implicit_tls`; any other port is plain, no STARTTLS.
  - **Posting reuses `compose_build`** through one new field `compose_t.newsgroups` (when set: a
    `Newsgroups:` header, and To may be empty). Why: compose already encodes names and subjects
    (RFC 2047), the body, `References` and the `Message-ID`; a second builder would copy that.
  - **Server and settings:** default `news.eternal-september.org:563` (free account, TLS, text
    groups only, posting allowed). Keys `[usenet]` in `system.conf`: `server` (`host:port`), `user`,
    `name`, `email` (the From), `page` (articles per load, default 200). Password in
    `$HOME/.usenet-password`, signature in `$HOME/.usenet-signature` (mail's pattern: never in
    `system.conf`, which `config` lists). An Options dialog (first run, Usenet > Options...) with
    Test connection; it warns when a password would go in clear (a plain port). Login (AUTHINFO
    USER/PASS) right after the greeting when a user is set, since many servers answer 480 before
    GROUP.
  - **Groups:** superseded by "Usenet group tree (17.20e)" below.
  - **Read state in `$HOME/.newsrc`**, the standard format (`group: 1-1000,1005`; `!` instead of
    `:` for unsubscribed): subscriptions and read articles in one file other newsreaders know.
  - **Layout like mail:** subscribed groups with unread counts on the left; the thread tree
    (`ui_tree`, built from `References`, newest activity first, unread marked) top right; the
    article in a `ui_view` below. Opening a group loads its newest `page` articles with `OVER`
    (`XOVER` when the server answers 500); a "Load older" item loads the page before. Opening an
    article marks it read; Mark group read and Mark unread.
  - **No disk cache:** overview fetched on each group open, bodies on demand, 1 MB per article.
  - **Showing an article:** a header block (From, Date, Newsgroups, Subject), then the text as
    escaped Markdown with every line break kept (mail's text/plain way); lines starting with `>`
    become blockquotes by depth.
  - **Not in 17.20:** several servers, cancel or supersede, kill files and scoring, search,
    offline reading, reply by e-mail, cross-posting from New post, a CLI, drafts.
  - **Tests:** host tests with a fake NNTP server (as `test_imap.c`); host tests of the program's
    pure parts; the board test opens the window and the dialogs only; a real server is a check by
    hand.
- **2026-12-21, Usenet: choices made while building (17.20a-d).**
  - **NNTP client (a):** greeting 400 gives EIO and 502 EACCES (the plan's errno list); AUTHINFO USER answered 281 needs no PASS; OVER treats 420 as an empty range too; `nntp_article` empties `out` first, and on any error it stays empty; after ETIMEDOUT, ECANCELED, EIO or ENOMEM the caller reconnects (no "broken" flag; other errors leave the connection usable, EMSGSIZE drains the reply); group names, LIST patterns and credentials with spaces, controls or line breaks are EINVAL with nothing sent.
  - **Pure parts (b):** `threads_parse_date` reads RFC 5322 dates (`mail_date.c` reads only IMAP's INTERNALDATE); `post.c` reuses `reply_subject` from mail; compacting a saved `.newsrc` line is the caller's `newsrc_mark_upto(g, low - 1)`; a multipart without a usable boundary is read as plain text; the quote is followed by a blank line and `-- ` plus the signature (bottom posting); a part's line break before its boundary belongs to the delimiter and is dropped.
  - **Window (c):** unread counts come from one COUNTS job (a GROUP per subscribed group, at most 120); the Subscribe pattern must start with a name (no `*`: the full list is megabytes); opening a group marks 1..low-1 read (keeps `.newsrc` short), marks are saved on group change and on quit; a non-563 port with a user asks before saving (password in clear); `usenet` builds with mail's `mail_conf.c` (`mail_hostport`) and `mail_reply.c`, not copies.
  - **Posting (d):** the network thread never repeats a POST after a reconnect (the first may have gone through); New post (Ctrl+N) and Follow-up (Ctrl+R) are enabled by context and the reason for a refusal (no address, 201 greeting, `Followup-To: poster`) is on the status line, not a dimmed item; groups are checked as letters, digits and `. + - _`; a follow-up writes `References` but not `In-Reply-To`.
- **2026-12-22, Usenet group tree (17.20e).** (Andre.) Subscribe shows the groups as a tree by
  hierarchy, because a pattern search needs the name to be known already. The whole list is
  downloaded once and saved in `$HOME/.newsgroups` (first line `# host:port`), with a Refresh
  button: NNTP has no "children of" command, and asking per branch (`LIST ACTIVE comp.*`) needs a
  fixed top level and downloads thousands of lines on every opening. The network thread saves the
  file, so a download outlives the dialog; the pattern field is a local substring Filter. A tree of
  subscribed groups in the main window was turned down (no help finding groups).
- **2026-12-22, Usenet major hierarchies (17.20f).** (Andre.) The top level of Subscribe lists the
  major hierarchies first, then a separator row, then the rest alphabetically, because a real
  server has hundreds of small and regional hierarchies that bury the useful ones. Major is the
  `[usenet] major` key (names separated by spaces or commas, in the order shown; set but empty:
  no major section), default the Big 8 plus `alt` (`comp humanities misc news rec sci soc talk
  alt`); a key rather than a fixed list so a regional reader can add e.g. `de`; turned down: a
  fixed list only, and "the N largest hierarchies" (depends on the server, promotes dead ones).
  Only the top level is split; only top-level names count; exact, case-sensitive match. The
  separator is a plain tree row that is not a group; it shows only when both sides have rows.
  No field in Options (`config set` only).
