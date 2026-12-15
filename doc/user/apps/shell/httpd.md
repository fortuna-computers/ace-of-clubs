# httpd

An HTTP file server: browse and download the board's files from a web browser or
`curl`.

## Synopsis

```
httpd [-p PORT]
```

## Description

Serves the whole file tree over plain HTTP: `/` lists `/sd` and `/sys`, a folder
is shown as an HTML page (folders first, then files by name, with size and date),
and a file is sent as it is, with its type taken from the extension (`.html`,
`.txt`, `.png`, ...; anything else is `application/octet-stream`). A folder asked
for without its final `/` is redirected to it. `GET` and `HEAD` work today;
`PUT`, `DELETE`, `MKCOL` and `MOVE` (upload, delete, new folder, rename) answer
`501 Not Implemented` until they are built, and other methods `405`. `/sys` is
read-only.

It runs in the foreground until it is killed; start it by hand (`httpd &`), or let
`init` run it as a service: it is defined as one (`services.httpd`), so
`service start httpd` starts it and `config set init.services httpd` starts it at
every boot ([init](init.md#services)).

Every request needs the password (HTTP Basic authentication; the user name can be
anything). A browser asks for it once and remembers it. A wrong password gets its
`401 Unauthorized` after 2 seconds.

Up to 4 connections at once; a fifth gets `503 Service Unavailable`. Each
connection carries one request and is closed after the answer. A connection that
sends or receives nothing for 30 seconds is closed. Paths are percent-decoded and
checked: a `.` or `..` part, `%00`, `%2F` or a path of 256 bytes or more gets
`400 Bad Request`. Errors come as one line of text naming what failed, such as
`404 Not Found: /sd/x.txt`.

**HTTP is clear text**, so the password and the files cross the network
unprotected. For that reason only addresses on the local network are accepted by
default (see `allow`). Don't expose the board to the Internet.

The log (one line per answer: the client's address, the method, the path and the
status, such as `httpd: 192.168.1.5: GET /sd/x.txt 200`) goes to standard error.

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
```
