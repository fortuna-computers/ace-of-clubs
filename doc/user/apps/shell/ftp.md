# ftp

An FTP client: one-shot downloads, listings and uploads by URL, and an `ftp>` prompt with the usual commands.

## Synopsis

```
ftp [-qv] URL [FILE]
ftp [-qv] -l URL
ftp [-qv] -u FILE URL
ftp [-qv] [HOST [PORT]]
```

## Description

With a URL, `ftp` does one thing and exits. A file URL is downloaded to FILE (default: the file's base name in the current folder; `-` writes to standard output). A folder URL (no path, or a path ending in `/`) is listed, one name per line. A file URL the server does not have, but whose path is a folder, is listed too (a folder given without its closing slash). `-u` uploads FILE; a URL ending in `/` keeps FILE's base name.

With a host, or with no argument, `ftp` starts the prompt (see below).

URLs are `ftp://[user[:password]@]host[:port]/path`. The path is absolute (`ftp://host/pub/x` is `/pub/x`). Without a user the login is anonymous. A user without a password asks for it on the terminal with echo off (when standard input is not a terminal the password is empty). Percent-escapes (`%20`) work in the user, password and path.

Only plain FTP is spoken: passive mode, binary transfers, no encryption, so the password crosses the network in the clear. Names listed by the server come out as it sent them.

## Options

| Option | Meaning |
|---|---|
| `-l` | list in long form: type (`d`, `l` or `-`), size, date (local time, `?` if unknown), name |
| `-u FILE` | upload FILE to the URL |
| `-q` | no progress meter (shown on a terminal only, and not when writing to standard output) |
| `-v` | print the dialog with the server on standard error (`> USER x`, `< 230 ...`; the password as `****`; the login itself is not shown) |

Failures print `ftp: PATH: reason` (the server's text, such as `550 No such file`) or `ftp: HOST: reason`, and exit with 1; a download that fails removes the partial file. Wrong usage prints the usage and exits with 2.

## The prompt

`ftp HOST [PORT]` connects as anonymous. The prompt `ftp> ` is shown only when standard input is a terminal, so a script can be piped in or redirected: `ftp -q host < script`. Words are split on blanks; `"..."` keeps blanks in a name. Errors are printed and the prompt goes on; the exit status is 1 if the last command failed.

| Command | Does |
|---|---|
| `open HOST [PORT]` | connect and log in as anonymous |
| `user NAME [PASS]` | log in again as NAME (asks for the password when missing) |
| `close` | end the session |
| `ls [PATH]`, `dir [PATH]` | list names / list in long form |
| `cd PATH`, `pwd` | change and print the remote folder |
| `lcd [PATH]`, `lpwd` | change and print the local folder (`lcd` alone: `$HOME`) |
| `get REMOTE [LOCAL]`, `put LOCAL [REMOTE]` | download, upload (default: the base name) |
| `mkdir`, `rmdir`, `rm PATH`, `rename FROM TO` | change the remote folder's contents |
| `size PATH` | the size of a remote file |
| `verbose` | toggle the dialog trace |
| `help`, `quit` (`bye`, end of input) | |

A command that needs a session says `ftp: not connected`. If the connection dies, `ftp: connection lost; use open`.

## Limits

No `mget`/`mput`, wildcards, active mode, ASCII mode, resume or FTPS. Connecting and each reply give up after 15 seconds, a transfer that moves no byte for 30. See [the FTP library](../../../developer/lib-ftp.md).

## Examples

```sh
ftp ftp://ftp.gnu.org/gnu/
ftp -l ftp://ftp.gnu.org/gnu/hello/
ftp ftp://ftp.gnu.org/gnu/hello/hello-2.12.tar.gz /sd/hello.tgz
ftp -u report.txt ftp://me@example.com/incoming/
printf 'open example.com\ncd pub\nls\nquit\n' | ftp
```
