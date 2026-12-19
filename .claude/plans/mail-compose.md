# Plan: composing and drafts (17.4c4, 17.4c5)

Goal: the Compose window of `mail` (send, reply, reply all, forward, signature) and drafts on
the server. Needs 17.4b (`smtp_send`, `compose_build` with `parts`, `draft`, `message_id`) and
17.4c1-c3 (`mail.c`, `mail_net`, `mail_conf`, `mail_folders`, `body`).

Decisions: `modules/apps/mail.md` "E-mail (17.4)" (compose window, signature place, drafts).
Reference only: 8.18's compose dialog in `git show 48b938a^:programs/wm/mail/mail.c`.

## 17.4c4: Compose window and sending. Effort M.

1. `mail_compose.[ch]`: a second top-level window of the process (`ui_window_new`, not a
   dialog: the main window keeps working), one at a time: New/Reply/Forward while it is open
   brings it to the front instead (status line says so). Fields From (label: `name <user>`),
   To, Cc, Subject; the body `ui_area`; an attachment `ui_list` (name, size) with Attach...
   (file dialog) and Remove; buttons Send and, in c5, Save draft. Resizable; the body takes
   the rest.
2. `mail_reply.[ch]` (plain C, host-tested), the text the window starts with:
   - New: empty body, then `\n\n-- \n<signature>` when the signature file is not empty.
   - Reply: To = Reply-To or From; Reply all: plus the original To and Cc, minus the user's
     own address (compared case-blind) and duplicates. Subject `Re: ` unless it already starts
     with `Re:` (case-blind). In-Reply-To = the Message-ID, References = old References plus
     it. Body: an empty line for the cursor (the cursor starts there), the signature block,
     then `compose_reply_quote` of the shown text (HTML-only messages: the tag-stripped text
     from `body_decode(..., html=true)`).
   - Forward: Subject `Fwd: `, empty To, the signature, then `compose_forward`; the original's
     attachments are fetched (`PART`, in memory) and listed in the attachment list as memory
     parts (`compose_part_t`), removable like file ones.
   Tests: each address rule (Reply-To wins, own address dropped, duplicates, a group of 40
   addresses capped at `compose_parse_addrs`' limit with an error), Re:/Fwd: prefixes, the
   signature present or absent, `-- ` with its trailing space.
3. Sending: `compose_parse_addrs` on To and Cc first (errors name the address, the window
   stays). Job `SEND` on the mail thread: `compose_build`, then `smtp_send` (opens its own
   SMTP connection), then, if `sent_copy`, `imap_append` to Sent with `\Seen`. Status
   "Sending..." in the compose window, buttons disabled meanwhile; success closes the window
   and the main status says "Sent to <first address> (+N)"; failure shows the SMTP error and
   keeps everything. After a sent Reply, `\Answered` is added to the original.
4. Closing with changes (body, fields or attachments differ from the start): Yes/No/Cancel
   "Discard this message?" in c4; c5 turns it into Save/Discard/Cancel.
5. Board: `mail.t` opens Compose (Ctrl+N) with no server, types into To and Subject, Send
   with a bad address shows the error, close asks the question. Real sending: check by hand
   (COVERAGE "Checks by hand": send, reply, reply all, forward with an attachment, to Gmail).
6. Docs: `doc/user/apps/gui/mail.md` (Compose, reply rules, signature). mail.md Code map.

## 17.4c5: drafts. Effort S.

1. Save draft (Ctrl+S, button): job `DRAFT`: `compose_build` with `draft = true` and the
   draft's Message-ID (made on the first save, kept after), `imap_append` to the Drafts folder
   (`mail_folders`) with `\Draft \Seen`. Then the old copy, if any, is deleted: by the UID
   `imap_append` returned last time, or, when that was 0 (no UIDPLUS), by
   `UID SEARCH HEADER Message-ID <id>` minus the new UID. No Drafts folder: Save draft is
   disabled with a tooltip/status line saying why.
2. Closing with changes asks Save/Discard/Cancel (Yes = save, No = discard) when a Drafts
   folder exists.
3. Opening a message in the Drafts folder (Enter or double-click in the list) opens it in
   Compose instead of the reading pane: To, Cc, Subject, body (text/plain part), and its
   attachments fetched as memory parts; In-Reply-To/References kept. Sending it deletes the
   draft (by its UID) after the send succeeds.
4. Tests: host test of the "which old copy to delete" choice (UID known, UID 0 with a search
   result of one, two or zero UIDs) in `mail_reply` or a small `mail_draft.[ch]`; the fake
   IMAP server of `test_imap.c` is not needed for it.
5. Board: `mail.t` checks Ctrl+S with no server shows an error and keeps the window.
   Hand check (COVERAGE): save a draft, see it in Gmail's web Drafts, edit it there, reopen,
   send; the draft is gone.
6. Docs: user page (drafts).
