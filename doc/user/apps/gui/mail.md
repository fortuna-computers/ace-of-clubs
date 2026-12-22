# Mail

## What it does

An e-mail client in a window, over IMAP (reading) and SMTP (sending). The
Start menu has it under Internet > Mail. This page covers the window, the
Options dialog, the folder and message lists, reading, the actions and
writing messages and drafts kept on the server.

```
mail
```

Without the window manager running it prints
`mail: can't reach the window manager: ...` and exits 1. Every line of the
status bar is also written to stderr, and so is the time an HTML message took to
appear: `mail: view K KB html in N ms` (it is laid out away from the window's
thread, so the window keeps answering meanwhile).

## How to use it

### The window

A folder tree on the left (INBOX, Drafts, Sent, Archive, Trash and Junk
first, then the others A-Z, nested by the server's separator), the message
list on the right with the reading pane under it, and a status line. The
list has the columns mark (`*` unread, `!` flagged), From, Subject and
Date. When the server has more, the last row is "Load older messages".
While a message is loading, the reading pane shows *Loading...*. If it can't
be read, the pane is left empty and the status line says why.

Menus: **Mail** (Refresh, F5; Options...; Quit), **Message** (New message,
Reply, Reply all, Forward, Mark unread, Flag, Archive, Move to..., Delete, Load
older messages, Save attachment, Stop saving) and **View** (Prefer HTML, Theme...).
The open folder is synced every `check` minutes (0 turns it off).

### Reading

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

### Actions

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

### Writing messages

**New message** (Ctrl+N), **Reply** (Ctrl+R), **Reply all** (Ctrl+Shift+R) and
**Forward** (Ctrl+Shift+F, the last three on the selected message once it is
shown) open the Compose window: a second window of the program, so the main
window goes on working. One message at a time: asking for another while one is
open puts the keyboard in the open one and says so on the status line.

The window has From (your name and address from the Options, read only), To, Cc,
Subject, a list of attachments (**Attach...** opens the file dialog, **Remove**
drops the selected one) and the text, plain UTF-8. **Send** (or Enter in a field,
or Ctrl+Enter in the text) checks the addresses first: a bad one is named on the
status line and nothing is sent. Addresses are separated by commas or semicolons
and may be `Name <a@b.org>` or `"Doe, John" <a@b.org>`; at most 32 in To and 32
in Cc. While the message goes ("Sending...") the buttons are dimmed and the
window can't be closed. On success the window closes and the main status line
says "Sent to a@b.org (+2)"; on failure the server's answer is shown (a 535 means
the App Password is wrong) and the message stays as it was. Attachments add up to
at most 6 MB.

- **Signature.** The text of the signature (Options) goes after a `-- ` line at the
  end of a new message, and between your text and the quote in a reply or forward.
- **Reply** writes to the Reply-To address, else the sender. **Reply all** adds the
  original To and Cc, without your own address (any letter case) and without
  repeats. The subject gets `Re: ` unless it has one. The reply carries
  `In-Reply-To` and `References`, so the mail programs of the others keep the thread;
  the text starts with an empty line (the cursor is there), then the signature,
  then `On <date>, <sender> wrote:` and the original text with `> ` in front of each
  line (HTML messages: the text without tags; very long ones are cut at 48 KB). After
  it is sent the original gets the `\Answered` flag.
- **Forward** has `Fwd: ` in the subject, an empty To and the original text under a
  "Forwarded message" block with its From, Date, Subject and To. Its attachments are
  fetched in the background (one at most 1 MB) and appear in the list; they can be
  removed like the files you attach. **Send** waits until they are all in.
- **Save a copy in Sent** (Options) files the sent message in the Sent folder after
  the SMTP server took it; Gmail keeps its own copy, so it is off by default. If the
  copy or `\Answered` fails, the message was sent anyway and the status line says so.
- **Drafts.** **Save draft** (the button, or Message > Save draft, Ctrl+S) files the
  message in the server's Drafts folder with the `\Draft` flag, To and Cc may be empty
  (they must still be valid addresses). Saving again replaces the earlier copy: the
  window deletes it, by its UID or, when the server does not report UIDs, by the
  draft's Message-ID. A server with no Drafts folder leaves the button dimmed. Select
  a message in the Drafts folder and press Enter (or double-click) to open it in
  Compose, with its attachments fetched as for a forward; sending it deletes the draft.
  Only the plain text of a draft comes back (a draft written in another program as HTML
  shows without tags); a reply's `\Answered` flag is not set when its draft is sent.
- **Closing** with changes (any field, the text or the attachments) asks "Save this
  message as a draft?" when the server has a Drafts folder: Yes saves it and closes when
  the server has it, No discards, Cancel stays. Without a Drafts folder the question is
  "Discard this message?". Quitting the program asks the same.

### First run: Options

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
the dialog (SMTP is only tried when you send). The test logs the app out of
the server for a moment; it reconnects on the next action. A failure is also
written to stderr (`mail: test: ...`). OK checks the values, names
what is wrong, and saves.

### Where things are kept

- Settings: section `mail` of the [config](../shell/config.md) store: `imap`,
  `smtp`, `user`, `name`, `check`, `page`, `html`, `remote_images`,
  `mark_read`, `sent_copy`, `confirm_delete`. A number out of range falls
  back to its default with a line on stderr.
- Password: `$HOME/.mail-password`; signature: `$HOME/.mail-signature`.
- The headers are cached per account, so the list shows at once.
