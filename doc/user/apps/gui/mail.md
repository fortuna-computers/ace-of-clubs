# Mail

Reads e-mail over IMAP in a window, Gmail first. It shows the folders, the messages of a folder
and the text of the one you pick. The headers of each folder are kept on the SD card, so a folder
opens at once, even with Wi-Fi off. You can mark, flag and delete messages and save attachments;
sending is not built yet.
Start it from the Start menu (**Accessories**, **Mail**).

## Setting up Gmail

Gmail does not take your account password from a program: it needs an **App Password**.

1. Turn on 2-Step Verification for the Google account.
2. Open `myaccount.google.com/apppasswords` in a browser and make an App Password (16 letters).
3. Start `mail`. The first time it opens the **Mail account** dialog: your name, your address,
   the IMAP server (`imap.gmail.com:993`, filled in), the SMTP server (`smtp.gmail.com:465`, filled
   in) and the App Password. Open the dialog again with **Mail > Account...**.

The settings go to `[mail]` (below); the App Password goes to `$HOME/.mail-password` (one line,
mode 0600 where the file system keeps modes), not to `system.conf`, which `config` lists.

## Usage

```
mail
```

Takes no arguments. Without the window manager it prints `mail: can't reach the window manager: ...`
and exits 1.

## The window

The folder tree is on the left (INBOX first, then the others; Gmail's are under `[Gmail]`). The
message list is at the top right, newest first, with the columns mark, From, Subject and Date.
The mark column shows `*` for an unread message and `!` for a flagged one. The reading pane is
below: a block with From, To, Cc, Date and Subject, then the text. The text is shown as it is
(no Markdown, no links); a message with only an HTML part is shown as plain text with the tags
removed. Text over 256 KB is cut, with a note. Character sets: UTF-8, US-ASCII, ISO-8859-1,
ISO-8859-15 and Windows-1252; any other is read as ISO-8859-1.

Picking a folder shows its cached list at once, then syncs: the newest 50 messages the first time,
afterwards the messages that arrived since, the flags of the cached ones, and the removal of
messages deleted elsewhere. The cache holds 500 messages per folder, in
`/sd/var/mail/<address>/<folder>.idx`, and is emptied when the server renumbers the folder
(UIDVALIDITY). Message bodies are never cached: each is fetched when you pick it.

Opening a message marks it read (`\Seen`, on the server and in the cache). A message with
attachments (any part that is not the text shown) gets a small list between the message list and
the text: a line per attachment with its name and size. Double-click or press Enter on one, or use
**Message > Save attachment...**, to pick a file name and save it (decoded) to the SD card; the
status line shows the bytes saved, and **Message > Stop saving** cancels (the partial file is
removed). The folder you save to is remembered while the window is open. Saving is one job on the
network thread, so other actions wait for it.

**Load older messages** fetches the next 50 messages below the oldest one listed (the cache keeps
500 per folder). **Delete** moves the message to the Trash folder the server marks (Gmail:
`[Gmail]/Trash`) without asking; in the Trash itself, or when the account has no Trash folder, it
asks and then removes the message for good.

The status line at the bottom shows what is happening (`Connecting...`, `Loading the message...`)
and what failed. When the server can't be reached it says `Offline: showing cached headers`. A
wrong App Password says so and points to **Mail > Account...**.

## Keys and menu

| Item | Key | Does |
|---|---|---|
| Mail > Account... | | the account dialog |
| Mail > Refresh | F5 | syncs the open folder (first connects, if it never did) |
| Mail > Quit | Ctrl+Q | |
| Message > Mark unread | Ctrl+U | clears `\Seen` on the picked message |
| Message > Flag / Unflag | Ctrl+L | toggles `\Flagged` (`!` in the list) |
| Message > Delete | Del | to Trash, or for good in the Trash |
| Message > Load older messages | | the 50 messages below the oldest listed |
| Message > Save attachment... | | saves the picked attachment (the only one, if just one) |
| Message > Stop saving | Ctrl+. | cancels a save |

The open folder is also refreshed every `check` minutes.

## Settings

`[mail]` in `system.conf` (see the [configuration](../../configuration.md) page):

| Key | Default | Meaning |
|---|---|---|
| `imap` | `imap.gmail.com:993` | IMAP server, `host:port` (993 is implicit TLS; any other port must offer STARTTLS) |
| `smtp` | `smtp.gmail.com:465` | SMTP server, for sending (not built yet) |
| `user` | empty | the account's address, also the login |
| `name` | empty | your name, for the From line when sending |
| `check` | `5` | minutes between automatic refreshes of the open folder; 0: never |

## Limits

One account; no IDLE (new mail shows on Refresh or at the next check); at most 1 MB of a message
body is fetched. The library under it is described in [mail library](../../../developer/mail.md).
