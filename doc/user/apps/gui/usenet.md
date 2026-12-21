# Usenet

## What it does

A newsreader in a window: it reads the text articles of Usenet newsgroups
over NNTP (RFC 3977), on port 563 (TLS) by default. The Start menu has it
under Internet > Usenet. Text only: pictures and binary posts (yEnc,
uuencode) are not shown. It also posts new articles and follow-ups.

```
usenet
```

Without the window manager running it prints
`usenet: can't reach the window manager: ...` and exits 1. Every line of
the status bar is also written to stderr.

## How to use it

### The first run

With no `[usenet]` server saved, the Options dialog opens with the default
server, `news.eternal-september.org:563` (a free account: sign up at
eternal-september.org, then enter the user name and password here). Pick OK
to save, or Cancel to leave it for later (Usenet > Options...).

### Options

| Field | Meaning |
|---|---|
| Server | `host` or `host:port` (default port 563, TLS). Any other port is plain text. |
| User, Password | The login (AUTHINFO). Leave both empty for a server that needs none. |
| Your name, Your address | The From of your posts. Posting needs the address. |
| Per load | Articles fetched when a group opens or when you load older ones (10 to 1000, default 200). |
| Signature | Text for the end of your posts. |

A user on a port other than 563 asks first: the password would go over the
network in clear. Test connection logs in with what the dialog shows and
says whether posting is allowed. The settings are the `[usenet]` keys of
`system.conf` (`server`, `user`, `name`, `email`, `page`); the password is
in `~/.usenet-password` and the signature in `~/.usenet-signature`.

### The window

Subscribed groups on the left, with the count of unread articles; the
thread tree of the open group on the top right (replies under what they
answer, the newest discussion first, `*` marks the unread); the article in
the reading pane under it, below a block with From, Date, Newsgroups and
Subject. Lines quoted with `>` show as quotes. Opening an article marks it
read. When the server has older articles, the last row of the tree is
"Load older articles".

Menus:

| Menu | Items |
|---|---|
| Usenet | Options..., Subscribe..., Quit (Ctrl+Q) |
| Group | Mark group read, Refresh (F5) |
| Article | Mark unread (Ctrl+U), New post (Ctrl+N), Follow-up (Ctrl+R) |
| View | Theme... |

### Posting

New post opens a window for an article to the open group; Follow-up answers
the article in the reading pane. The window has the groups (a follow-up's
cannot be changed), the subject and the text, which starts with your
signature (after `-- `), and for a follow-up the quoted article. The
groups are those of the article's `Followup-To` header, else its
`Newsgroups`; `Followup-To: poster` means the author wants e-mail, which
this program does not send, so the status line says so and no window opens.
The article has the references that make it a reply in the thread tree of
other newsreaders.

Post sends it; the status line of the main window says "Posted to ..." and
the window closes. When the server refuses (for example 441, with its
text), a message box shows its words and the window stays open. Close asks
before discarding what you typed. There is one article window at a time,
and the reader goes on working under it. A post is never repeated by the
program: if the connection breaks while posting, the answer is an error and
you decide whether to post again (the first may have gone through).
Posting is refused with a line on the status line when the server greeted
with "posting not allowed" or the address is not set.

### Subscribing

Usenet > Subscribe... asks for a pattern, for example `comp.lang.*`, and
lists the matching groups (at most 500; groups with `binaries` in the name
are left out). The whole list is megabytes, so a pattern must start with a
name. Select a group and press Subscribe or Unsubscribe; a `*` marks the
subscribed ones.

### What is kept

What you have read is in `~/.newsrc`, the format other newsreaders know
(`comp.lang.c: 1-1000,1005`; `!` instead of `:` for an unsubscribed group).
It is saved when you change group and when you quit. Nothing else is kept on
disk: the article list is fetched each time a group opens, and an article when
you select it (up to 1 MB).

## Details

- One connection is kept and reopened after an error; a connection the server
  dropped while idle is reopened once for the same request.
- A MIME article shows its first text part and a line "[N attachments not
  shown]"; yEnc and uuencode blocks inside a text article become "[binary data
  not shown]".
- The NNTP functions are in the [mail library](../../../developer/lib-mail.md).
