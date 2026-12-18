# FTP library (`sdk/ftp/`)

FTP as an SDK library: a client session over plain, passive-mode FTP (`ftp.h`), and the
parsers it is built on, which do no I/O (`ftp_url.h`, `ftp_reply.h`, `ftp_list.h`).
Transfers are binary only; there is no FTPS, no active mode and no resume. Its sources are
compiled into each program that uses them (a static part of your program, not the kernel's
ABI, no stability promise beyond the SDK's).

## Using it

Add `ACE_FTP` to the program's sources: `SOURCES ${ACE_FTP}` in CMake, `$(ACE_FTP)` as a
prerequisite in make, as for [HTTP](http.md). It holds the four `sdk/ftp/*.c` files and the
[network helpers](util.md) the session needs to connect. The header path (`-I sdk/ftp`) is
already in the SDK's flags.

```c
#include <ftp.h>        // the session; it includes the three below
#include <ftp_url.h>
#include <ftp_reply.h>
#include <ftp_list.h>
```

## `<ftp.h>`

```c
typedef struct ftp ftp_t;

ftp_t *ftp_open(const char *host, int port, const char *user, const char *pass,
                int timeout_ms, int cancel_fd, char *err, size_t err_size);
void ftp_close(ftp_t *f);
const char *ftp_error(const ftp_t *f);
void ftp_set_cancel_fd(ftp_t *f, int cancel_fd);
void ftp_set_trace(ftp_t *f, FILE *out);
void ftp_set_data_idle_ms(ftp_t *f, int ms);

typedef int (*ftp_progress_cb)(int64_t done, int64_t total, void *ctx);

int ftp_list(ftp_t *f, const char *path, ftp_entry **out, int *n, int *skipped);
int ftp_get(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx);
int ftp_put(ftp_t *f, const char *remote, int fd, ftp_progress_cb cb, void *ctx);
int ftp_pwd(ftp_t *f, char *out, size_t size);
int ftp_cwd(ftp_t *f, const char *path);
int ftp_mkdir(ftp_t *f, const char *path);
int ftp_rmdir(ftp_t *f, const char *path);
int ftp_delete(ftp_t *f, const char *path);
int ftp_rename(ftp_t *f, const char *from, const char *to);
int64_t ftp_size(ftp_t *f, const char *path);
```

### The session

- `ftp_open` connects (trying each address of the host), reads the greeting, logs in, asks
  `FEAT`, sends `OPTS UTF8 ON` when the server lists UTF8, and sets `TYPE I`. `timeout_ms`
  (`<= 0`: `FTP_TIMEOUT_MS`, 15 s) is the limit for the connect and for each reply.
  `user` NULL or `""` logs in as `anonymous` with the password `anonymous@`. For a named
  user, `pass` is sent when the server asks for one (reply 331), `""` if `pass` is NULL;
  a server that answers 230 right after `USER` gets no password. It returns NULL with
  `errno` set and, when `err` is not NULL, one line in `err`: `"HOST: reason"`, or the
  server's reply (`"530 Login incorrect."`).
- `cancel_fd` is as in [`http_run`](http.md): -1 for none; when it becomes readable the
  call in progress fails with `ECANCELED`, and the byte stays unread (the caller drains
  it). `ftp_set_cancel_fd` changes it for the next calls, for a worker that makes a new
  one per job.
- `ftp_close` sends `QUIT` (it waits at most one second for the answer), closes and
  frees. NULL is fine.
- `ftp_error` is the text of the last failure, `""` if none.
- `ftp_set_trace` prints each command and reply line to `out` (`> CWD /pub`,
  `< 250 ok`); the password is shown as `PASS ****`. NULL turns it off. It applies to the
  calls after it, so it does not show the login made by `ftp_open`.
- `ftp_set_data_idle_ms` sets how long a transfer may move no byte before it fails with
  `ETIMEDOUT` (default `FTP_DATA_IDLE_MS`, 30 s).

Every function that returns an int gives 0 on success, or -1 with `errno` set and
`ftp_error` describing it.

### Errors

| errno | When |
|---|---|
| `EACCES` | reply 530 or 532 (not logged in, or not allowed) |
| `ENOENT` | reply 550 (no such file or folder) |
| `ENOSPC` | reply 552 or 452 |
| `EINVAL` | reply 553 (name not allowed), or a path with CR or LF (refused before anything is sent) |
| `ECONNRESET` | reply 421, or the server closed the control or data connection |
| `EIO` | any other 4xx or 5xx reply (the transfer's 426, for one) |
| `EPROTO` | a reply that cannot be parsed |
| `ETIMEDOUT` | no reply within `timeout_ms`, or no data within the idle time |
| `ECANCELED` | the cancel fd, or a progress callback returned nonzero |
| `ENAMETOOLONG` | a path that does not fit a command line |
| `EHOSTUNREACH` | the host name did not resolve |
| `ENOTCONN` | the session is dead (below) |

**A dead session.** After `ECONNRESET`, `ETIMEDOUT`, `ECANCELED` or `EPROTO` the state of
the control connection is unknown (there is no `ABOR`: servers handle it badly). The
session closes its sockets and every later call fails with `ENOTCONN` and `ftp_error`
`"not connected"`. Open a new session. The other errors leave the session usable.

### Listing

`ftp_list` lists `path` (NULL: the current folder) with `MLSD` when the server lists it in
`FEAT`, else with `LIST` (Unix and DOS/IIS formats). The entries come back in the server's
order in `*out`, `*n` of them; free them with `ftp_entries_free`. `*skipped` (may be NULL)
counts the lines no format matched. An empty folder gives `*n == 0`.

### Transfers

- `ftp_get` fetches `remote` into `fd`, writing it fully. `ftp_put` reads `fd` to the end
  and stores it as `remote`. Both open a passive data connection first (`EPSV`, and `PASV`
  for the rest of the session once `EPSV` was refused). The address in a `PASV` reply is
  ignored: the data connection goes to the control connection's address.
- `cb` (may be NULL) is called before the first byte and after each chunk with the bytes
  done and the total (-1 if unknown: from `SIZE` for a get, from `fstat` for a put of a
  regular file). Returning nonzero stops the transfer with `ECANCELED`, which ends the
  session.
- A transfer that moves no byte for the idle time fails with `ETIMEDOUT`. If the server
  closes the data connection and then says the transfer failed (426), the call fails with
  `EIO`.
- A put from a pipe or terminal waits for input with the cancel fd watched.

### Small commands

`ftp_pwd` gives the current folder (a quote inside the name, doubled by the server, is
decoded). `ftp_cwd`, `ftp_mkdir`, `ftp_rmdir`, `ftp_delete` and `ftp_rename` (`RNFR` then
`RNTO`; `RNTO` is not sent when `RNFR` is refused) do what their names say. `ftp_size`
returns the size, or -1 with `errno` (`ENOENT` when the server does not know the file).
Paths are sent as given (bytes, UTF-8 when the server accepted `OPTS UTF8 ON`).

### Example

Fetch a file to standard output:

```c
#include <stdio.h>
#include <unistd.h>

#include <ftp.h>

int main(void)
{
    char err[256];
    ftp_t *f = ftp_open("ftp.example.com", 21, NULL, NULL, 0, -1, err, sizeof err);
    if (f == NULL) {
        fprintf(stderr, "ftp: %s\n", err);
        return 1;
    }
    int rc = ftp_get(f, "/pub/README", STDOUT_FILENO, NULL, NULL);
    if (rc != 0)
        fprintf(stderr, "ftp: %s\n", ftp_error(f));
    ftp_close(f);
    return rc != 0;
}
```

## `<ftp_url.h>`

```c
typedef struct {
    char host[256];   // a name, an IPv4 address, or an IPv6 one without its brackets
    int port;         // FTP_PORT (21) when the URL has none
    char user[64];    // "" = anonymous; percent-decoded
    char pass[128];   // "" = none given; percent-decoded
    char path[512];   // percent-decoded, always starts with '/' ("/" for none)
    bool dir;         // the path is empty or ends in '/'
} ftp_url_t;

int ftp_url_parse(const char *text, ftp_url_t *u);
int ftp_url_format(const ftp_url_t *u, char *out, size_t size);
```

- `ftp_url_parse` reads `ftp://[user[:pass]@]host[:port][/path]` (the scheme in any case).
  The path is absolute: `ftp://host/pub/x` is `/pub/x`, not RFC 1738's relative path. It
  returns 0, or -1 with `EINVAL` (another scheme, empty host, a port outside 1-65535, a
  bad `%XX`, a decoded NUL, CR or LF, or a `;type=` suffix) or `ENAMETOOLONG` (a field
  does not fit).
- `ftp_url_format` writes the URL back, with the password when there is a user and a password (a password without a user is
  not written), without the port when it is 21, re-encoding the path. It returns 0, or -1 (`ENAMETOOLONG`).

## `<ftp_reply.h>`

Assembles server replies from bytes, and reads the numbers out of a few of them. No I/O.

```c
void ftp_reply_init(ftp_reply *r);
int ftp_reply_feed(ftp_reply *r, const char *buf, size_t len, bool *done);
int ftp_parse_epsv(const char *text);
int ftp_parse_pasv(const char *text);
unsigned ftp_parse_feat(const char *text);
```

- `ftp_reply_feed` consumes up to `len` bytes and returns how many it used; `*done` is
  true when a whole reply is in `r->code` and `r->text` (the lines' text, without codes
  and dashes, joined by `\n`, at most `FTP_REPLY_MAX` bytes; the rest is dropped). The
  bytes it did not use belong to the next reply. Lines end with CRLF or a bare LF; a
  multi-line reply (`211-` ... `211 `) is one reply. It returns -1 with `EPROTO` for a
  line without a three-digit code or a code outside 100-599.
- `ftp_parse_epsv` returns the port of a `229 ... (|||6446|)` reply, any delimiter;
  `ftp_parse_pasv` the port of a `227 ... (h1,h2,h3,h4,p1,p2)` reply (the parentheses are
  optional; the address is ignored). Both return -1 with `EPROTO` if the text is
  malformed.
- `ftp_parse_feat` gives flags of what a `FEAT` reply lists: `FTP_FEAT_MLSD` (`MLST` or
  `MLSD`), `FTP_FEAT_UTF8`, `FTP_FEAT_SIZE`, `FTP_FEAT_EPSV`.

## `<ftp_list.h>`

```c
typedef enum { FTP_FILE, FTP_DIR, FTP_LINK, FTP_OTHER } ftp_type;
typedef struct {
    char *name;       // malloc'd, as the server sent it
    ftp_type type;
    int64_t size;     // -1: unknown
    time_t mtime;     // UTC; 0: unknown
} ftp_entry;

int ftp_list_parse_mlsd(const char *line, ftp_entry *e);
int ftp_list_parse_line(const char *line, time_t now, ftp_entry *e);
void ftp_entries_free(ftp_entry *v, int n);
```

- Both parsers take one line, without its line end. They return 1 when `e` holds an entry
  (free its `name`), 0 for a line to skip (`cdir` and `pdir` of MLSD, `total N`, `.` and
  `..`), -1 for a line that matches no format (`errno` is `ENOMEM` when the copy of the
  name failed).
- `ftp_list_parse_mlsd` reads RFC 3659 facts (`type`, `size` or `sizd`, `modify`), in any
  order and case; `OS.unix=slink` is a link.
- `ftp_list_parse_line` reads Unix `ls -l` lines (also without the owner and group
  columns) and DOS/IIS lines. A link's name is the part before ` -> `. A Unix date with no
  year takes the year of `now`, or the year before when that would put it more than a day
  in the future. Times in `LIST` carry no zone and are taken as UTC, which most servers
  use; on others the time is off by the server's offset.
- `ftp_entries_free` frees the names and the array.
