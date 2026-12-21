# Usenet

## What it does

A newsreader in a window: it reads the text articles of Usenet newsgroups
over NNTP (RFC 3977), on port 563 (TLS) by default. The Start menu has it
under Internet > Usenet. Text only: pictures and binary posts (yEnc,
uuencode) are not shown. Posting is not in this version.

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
| Your name, Your address | The From of your posts (used when posting arrives). |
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
| Article | Mark unread (Ctrl+U), New post and Follow-up (dimmed until posting arrives) |
| View | Theme... |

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
