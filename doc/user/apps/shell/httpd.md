# httpd

An HTTP file server: browse, download, upload and manage the board's files from
a web browser or `curl`.

## Synopsis

```
httpd [-p PORT]
```

## Description

Serves the whole file tree over plain HTTP: `/` lists `/sd` and `/sys`, a folder
is shown as an HTML page (folders first, then files by name, with size and date),
and a file is sent as it is, with its type taken from the extension (`.html`,
`.txt`, `.png`, ...; anything else is `application/octet-stream`). A folder asked
for without its final `/` is redirected to it. Files are managed with `PUT`,
`DELETE`, `MKCOL` and `MOVE` (upload, delete, new folder, move or rename; see
[Methods](#methods)); other methods get `405`. `/` and `/sys` are read-only.

It runs in the foreground until it is killed; start it by hand (`httpd &`), or let
`init` run it as a service: it is defined as one (`services.httpd`), so
`service start httpd` starts it and `config set init.services httpd` starts it at
every boot ([init](init.md#services)).

Every request needs the password (HTTP Basic authentication; the user name can be
anything). A browser asks for it once and remembers it. A wrong password gets its
`401 Unauthorized` after 2 seconds.

Up to 4 connections at once; a fifth gets `503 Service Unavailable`. Each
connection carries one request and is closed after the answer. A connection that
sends or receives nothing for 30 seconds is closed, and so is one whose request
head (the lines before the body) isn't complete 10 seconds after it connected, so
a slow client can't hold the connections. Paths are percent-decoded and
checked: a `.` or `..` part, `%00`, `%2F` or a path of 256 bytes or more gets
`400 Bad Request`. Errors come as one line of text naming what failed, such as
`404 Not Found: /sd/x.txt`.

**HTTP is clear text**, so the password and the files cross the network
unprotected. For that reason only addresses on the local network are accepted by
default (see `allow`). Don't expose the board to the Internet.

The log (one line per answer: the client's address, the method, the path and the
status, such as `httpd: 192.168.1.5: GET /sd/x.txt 200`, and for an upload its
size, `PUT /sd/x.txt 201 (12345 bytes)`) goes to standard error.

## In a browser

Open `http://<board>/sd/` and give any user name and the password. A folder shows its
entries; a click opens a folder or downloads a file. Where the folder can be written
(not `/` or `/sys`) the page also has:

- **Upload** and **New folder** at the top, **Rename** and **Delete** on each row
  (Delete of a folder asks first and says "and everything in it").
- **Drag & drop:** drop files anywhere on the page to upload them to the folder shown.
  Dropped folders are not uploaded; the status line names them.
- If a file of that name is already there, one question lists the names and asks to
  replace them; Cancel skips only those files.
- Files upload one at a time, each with a progress bar; the page reloads when all are done
  (or shows a "Reload" link if one failed, with the server's error text).

The page's style and script are `/sys/etc/httpd/page.css` and `page.js`, inlined in every
listing; without them the listing still works, as plain HTML.

## Methods

| Method | Does | Answers |
|---|---|---|
| `GET`, `HEAD` | sends a file or a folder's listing | `200`, `301` (folder without `/`), `404` |
| `PUT PATH` | uploads the request's body to the file PATH, creating or replacing it | `201` (created), `204` (replaced) |
| `DELETE PATH` | deletes a file, or a folder with everything in it | `204` |
| `MKCOL PATH` | makes a folder | `201` |
| `MOVE PATH` | moves or renames PATH to the `Destination` header's path | `201` |

Changing anything under `/sys` or `/` gets `403 Forbidden: /sys is read-only`;
deleting or moving `/sd` itself gets `403` too.

**PUT.** An upload whose body starts with `\x7fELF` or `#!` is made executable (mode 755), so uploaded programs and scripts run without `chmod`. The body needs a `Content-Length`: a chunked body (what `curl -T -` sends
from standard input) gets `411 Length Required`. The body is written to
`PATH.part` as it arrives (`PATH.1.part` to `PATH.9.part` when that name is
taken: an existing file is never overwritten) and renamed over PATH once it is
complete, so an upload cut short (the connection dropped, 30 seconds without data, the card full) leaves
the old file as it was and removes the `.part` file. PATH ending in `/` or naming
a folder gets `409 Conflict`, and so does a folder that doesn't exist to hold it,
or another upload to PATH still under way. A full card gets
`507 Insufficient Storage`. For a request with `Expect: 100-continue` (curl sends
it for big files), `httpd` checks all this before it asks for the body.

**DELETE** of a folder deletes everything in it, deepest first. If a part fails
(a file can't be deleted), it stops there with `500` naming that part; what was
deleted before stays deleted. A missing PATH gets `404`.

**MKCOL** gets `405` when PATH exists, `409` when the folder to hold it doesn't,
and `415` if the request has a body.

**MOVE** takes the destination from the `Destination` header, a path
(`/sd/new.txt`) or a URL (`http://192.168.1.40/sd/new.txt`), percent-encoded like
a request path. It never overwrites: a destination that exists gets
`412 Precondition Failed` (an `Overwrite` header is ignored). A missing or bad
`Destination` gets `400`; moving a folder into itself `409` (names compared
ignoring case, as FAT does: `/sd/Photos` into `/sd/photos/x` too); a source equal to
the destination `403`.

## Options

| Option | Meaning |
|---|---|
| `-p PORT` | the port to listen on (default: `httpd.port`, else 80) |

## Settings

The password and the address filter are in the `[remote]` section, shared with
[telnetd](telnetd.md).

| Key | Meaning |
|---|---|
| `remote.password` | the password, 1 to 64 bytes. **Required**: without it `httpd` refuses to start |
| `remote.allow` | `lan` (the default): only 127/8, 10/8, 172.16/12, 192.168/16 and 169.254/16 may connect (others are closed at once). `any`: every address |
| `httpd.port` | the port (default 80) |

## Exit status

0 never (it runs until killed), 1 for a setup error (no password, a bad setting,
the port can't be bound), 2 for a usage error.

## Examples

```sh
config set remote.password 'my secret'
service start httpd
wifi          # shows the board's address, e.g. 192.168.1.40
```

Then, from another machine (by address: the board's name is not announced on the
network):

```sh
# a browser: http://192.168.1.40/sd/
curl -u ':my secret' http://192.168.1.40/sd/notes.txt
curl -u ':my secret' -o song.mp3 http://192.168.1.40/sd/music/song.mp3
curl -u ':my secret' -T song.mp3 http://192.168.1.40/sd/music/      # upload, keeps the name
curl -u ':my secret' -X MKCOL http://192.168.1.40/sd/photos
curl -u ':my secret' -X MOVE -H 'Destination: /sd/notes-old.txt' http://192.168.1.40/sd/notes.txt
curl -u ':my secret' -X DELETE http://192.168.1.40/sd/photos/
```

## From the PC: `ace-upload.sh`

`kernel/tools/ace-upload.sh` (in the source tree; needs bash and curl) uploads
one or more files:

```
ace-upload.sh FILE... DEST
```

DEST is a board folder ending in `/` (the files keep their names) or, with
exactly one FILE, a file path; it starts with `/`. It prints `FILE -> DEST` for
each file, and stops at the first failure with curl's message.

| Variable | Meaning |
|---|---|
| `ACE_HOST` | the board's address (required) |
| `ACE_PORT` | the port (default 80) |
| `ACE_PASSWORD` | the password; if it isn't set, the script asks once |

The password goes to curl through standard input, not on its command line (where
other users could see it with `ps`). Exit status: 0 all uploaded, 1 an upload
failed, 2 a usage error.

```sh
export ACE_HOST=192.168.1.40
kernel/tools/ace-upload.sh song.mp3 cover.png /sd/music/
```

With [sshd](sshd.md#file-transfer) running, `scp` and `sftp` copy files to and from the board too.
