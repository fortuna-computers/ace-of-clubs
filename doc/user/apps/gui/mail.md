# Mail

An e-mail client in a window, over IMAP (reading) and SMTP (sending). The
Start menu has it under Internet > Mail. This page covers the window, the
Options dialog, the folder and message lists and reading; actions and
writing messages come in later versions.

## Usage

```
mail
```

Without the window manager running it prints
`mail: can't reach the window manager: ...` and exits 1. Every line of the
status bar is also written to stderr.

## The window

A folder tree on the left (INBOX, Drafts, Sent, Archive, Trash and Junk
first, then the others A-Z, nested by the server's separator), the message
list on the right with the reading pane under it, and a status line. The
list has the columns mark (`*` unread, `!` flagged), From, Subject and
Date. When the server has more, the last row is "Load older messages".

Menus: **Mail** (Refresh, F5; Options...; Quit), **Message** (Mark unread,
Flag, Archive, Move to..., Delete, Load older messages, Save attachment, Stop
saving) and **View** (Prefer HTML).
The open folder is synced every `check` minutes (0 turns it off).

## Reading

Selecting a message shows it in the reading pane under a block with its
From, To, Cc, Date and Subject. The HTML part is shown when Prefer HTML is on
and the message has one; otherwise the plain text part (and the HTML one if
that is all there is). A message that has no text part says so. Text longer
than 256 KB is cut with a note. With Mark read on open the message becomes
read on the server and in the list.

**Pictures.** A picture inside the message (`cid:` in the HTML) is read from
the message's own parts. A picture on the web is *not* loaded unless Load
remote images is on: the block then has a line "Remote images are not
loaded. Load images"; click the link to load them for this message (web
pictures can tell the sender that you read it). A picture over 1 MB, or one
that cannot be decoded, stays as its alternative text.

**Attachments.** Every part that is not the text shown (files, pictures, anything
with a name) is listed in the block as "Attachments: name (size), ...". Click
a name, or use Message > Save *name*..., pick a file in the dialog and it is
saved, decoded, with the progress in the status line; Message > Stop saving
cancels it and removes the half-written file. Up to 16 attachments are
listed. Other links in a message are not opened: the status line shows
where they point.

## Actions

They work on the selected message and show at once in the list; the server
is told in the background.

| Command | Key | What it does |
|---|---|---|
| Mark unread / Mark read | Ctrl+U | Toggles `\Seen` (the `*` mark). |
| Flag / Remove flag | Ctrl+L | Toggles `\Flagged` (the `!` mark). |
| Archive | A | Moves the message to the archive folder: the server's Archive folder, else its "All Mail" (Gmail: this is how a message leaves the INBOX), else a folder called `Archive`. With none, the item says "no archive folder" and is dimmed; it is dimmed too in the archive folder itself. |
| Move to... | Ctrl+M | Opens the folder tree; pick a folder and OK. Folders the server cannot open are shown dimmed and can't be chosen, nor can the open folder. |
| Delete | Del | Moves the message to the Trash (the server's Trash folder, `[Gmail]/Trash`, `Trash` or `INBOX.Trash`) after asking, unless Confirm Delete is off. In the Trash itself, or when the server has no Trash, it removes the message for good and always asks. |

After a move, archive or delete the next message in the list is shown. If
the server refuses, the status line says so and the list goes back to the
server's state (the folder is loaded again).

## First run: Options

With no account (`mail.user` empty) the Options dialog opens and the status
line says "No account: Mail > Options...". The server fields start with
`imap.gmail.com:993` and `smtp.gmail.com:465`.

**Gmail needs an App Password**, not the account password: turn on 2-step
verification in your Google account, create an App Password (Security >
App passwords) and type it in the Password field.

Fields: IMAP server and SMTP server (`host` or `host:port`; default ports
993 and 465), user, name, password, check minutes (0-1440), messages per
load (10-200), the check boxes Prefer HTML, Load remote images, Mark read on
open, Save a copy in Sent, Confirm Delete, and the signature. **Test
connection** opens the IMAP server, logs in and out and shows the result in
the dialog (SMTP is only tried when you send). OK checks the values, names
what is wrong, and saves.

## Where things are kept

- Settings: section `mail` of the [config](../shell/config.md) store: `imap`,
  `smtp`, `user`, `name`, `check`, `page`, `html`, `remote_images`,
  `mark_read`, `sent_copy`, `confirm_delete`. A number out of range falls
  back to its default with a line on stderr.
- Password: `$HOME/.mail-password`; signature: `$HOME/.mail-signature`.
- The headers are cached per account, so the list shows at once.
