# Util library (`sdk/util/`)

Small helpers that several of the system's programs share, as an SDK library: its
sources are compiled into each program that uses them (a static part of your program,
not the kernel's ABI, no stability promise beyond the SDK's). One source file per
header, so a program pays only for what it uses.

## Using it

Add the library's source to the program's sources: `SOURCES ${ACE_UTIL_NET}` in
CMake, `$(ACE_UTIL_NET)` as a prerequisite in make, as for [WAV](wav.md). The header
path (`-I sdk/util`) is already in the SDK's flags.

| Header | Source variable | What |
|---|---|---|
| `<net_util.h>` | `ACE_UTIL_NET` | sockets: connect with a timeout, listen, accept |
| `<path_util.h>` | `ACE_UTIL_PATH` | the last component of a path |
| `<file_util.h>` | `ACE_UTIL_FILE` | read a whole file |
| `<b64.h>` | `ACE_UTIL_B64` | base64 encode and decode |
| `<fmt_util.h>` | `ACE_UTIL_FMT` | text for a file's size and date |
| `<size_util.h>` | `ACE_UTIL_SIZE` | read a size such as `64K` or `1M` |
| `<open_util.h>` | `ACE_UTIL_OPEN` | which program opens a file, and start it |
| `<bookmarks.h>` | `ACE_UTIL_BM` | a list of bookmarks (URL, title, description) and its file |
| `<art.h>` | `ACE_UTIL_ART` | the images of the [UI art sheet](formats.md#ui-art-sheet) as FVB files and runs of pixels |

## `<net_util.h>`

```c
int net_connect_to(const struct addrinfo *ai, int timeout_ms, int cancel_fd);
int net_listen_tcp(int port, int backlog);
int net_accept(int listener, char ip[16], uint32_t *addr);
int net_set_blocking(int fd, bool blocking);
uint32_t net_now_ms(void);
```

- `net_connect_to` returns a **blocking** socket connected to `ai`, or -1 with `errno`
  set. It waits at most `timeout_ms` (-1: as long as the stack takes) and fails with
  `ETIMEDOUT`. If `cancel_fd` (-1: none) becomes readable it gives up with `ECANCELED`;
  the readable byte stays unread, the caller drains it. A reset that answers the SYN is
  reported as `ECONNREFUSED`, as on Unix.
- `net_listen_tcp` returns a **nonblocking** IPv4 TCP socket listening on `port` of
  every address (`SO_REUSEADDR`), or -1 with `errno` set.
- `net_accept` takes the next connection from a listener as a **nonblocking** socket.
  `ip` gets the peer's address as text (`"?"` if unknown), `*addr` in host order. It
  returns -1 with `errno` set; `EAGAIN` means none is waiting.
- `net_set_blocking` sets or clears `O_NONBLOCK`: 0, or -1 with `errno` set.
- `net_now_ms` is a monotonic clock in milliseconds. It wraps after about 49 days: compare
  two readings with `(int32_t)(a - b)`.

Used by `ssh`, `gopher`, `telnet`, `nc`, `fetch` (connect), `httpd` and `telnetd`
(listen, accept, clock).

## `<path_util.h>`

```c
const char *path_base(const char *path);
```

The last component of `path`: what follows the last `/`. A path with no `/`, or one that
ends in `/`, is returned whole: `"/a/b"` gives `"b"`, `"b"` gives `"b"`, `"/a/b/"` gives
`"/a/b/"`, `"/"` gives `"/"`. The result points into `path`.

To clean a path (fold `.` and `..`, drop repeated and trailing slashes) use the kernel's
`ace_path_resolve` from [`<ace/path.h>`](ace/ace-path.md).

## `<file_util.h>`

```c
char *file_read_all(const char *path, size_t max, size_t *len);
```

Reads the whole regular file at `path` into a `malloc`'d buffer with a `'\0'` after the
last byte; free it with `free`. `*len` gets the byte count (`len` may be `NULL`). `max` is
the largest size accepted (0: no limit). Returns `NULL` with `errno` set: the `open` or
`read` error, `EISDIR` (not a regular file), `EFBIG` (larger than `max`), `EIO` (the file
ended before its size), `ENOMEM`.

## `<fmt_util.h>`

```c
void fmt_size(off_t size, char *out, size_t n);
void fmt_date(time_t t, char *out, size_t n);
```

`fmt_size` writes `12 B`, `1.5 KB`, `3.0 MB` (units of 1024; one decimal from KB up).
`fmt_date` writes local time as `2026-12-15 10:04`, and an empty string when `t` is 0 (a
ROM file has no date). Both truncate to `n` bytes with a `'\0'`.

## `<size_util.h>`

```c
int size_parse(const char *s, uint32_t *out);
```

Parses a size: decimal digits with an optional `K` or `M` suffix (either case,
1024-based), no spaces and no other suffix (`"64K"`, `"1M"`, `"65536"`). Returns 0
and sets `*out`, or -1 with `errno` `EINVAL` for a bad syntax or a value that does
not fit 32 bits. `ramdisk`, `init` and Settings read `fs.tmp_size` with it.

## `<open_util.h>`

```c
typedef enum { OPEN_NOTEPAD, OPEN_TERM, OPEN_HEXEDIT, OPEN_IMGVIEW, OPEN_MDVIEW, OPEN_PLAYER, OPEN_FROTZ, OPEN_SELF } open_opener;
open_opener open_with(const char *name, const unsigned char *head, size_t n, bool exec, bool gui);
const char *open_prog(open_opener o);
bool open_is_gui(const char *path, const unsigned char *head, size_t n);
int open_file(const char *path, const char **prog);
```

The table File Manager uses to open a file. `open_with` picks the program from the file's
name, its first bytes (`head`, up to 512; `n` may be 0) and two flags. `exec` (the file has
the execute bit, an ELF or a `#!` script, whatever its name) runs it in `OPEN_TERM`, or by
itself (`OPEN_SELF`) when `gui` says it is a window program. Otherwise the extension
decides, compared without regard to case: `.png`, `.jpg`, `.jpeg`, `.gif`, `.bmp`, `.fvb` and `.fvb.gz` in `OPEN_IMGVIEW`, `.md` in
`OPEN_MDVIEW`, `.wav`, `.mp3`, `.mod` and `.xm` in `OPEN_PLAYER`, `.z1`-`.z8`, `.zblorb` and `.zlb` (Z-code stories) in `OPEN_FROTZ`, `.txt`, `.c`, `.h`,
`.lua`, `.conf`, `.ini`, `.menu`, `.sh` and `.shrc` in `OPEN_NOTEPAD`; any other file with a
NUL byte in `head` goes to `OPEN_HEXEDIT`, the rest to `OPEN_NOTEPAD`.

`open_prog` gives the program's path (`/sys/wm/notepad`, `/sys/wm/term`, ...), `NULL` for
`OPEN_SELF`. `open_is_gui` is true for a window program: an ELF with a section named
`.ace.gui` (`WM_GUI_PROGRAM()` in `<wm_client.h>`), a `#!` script whose interpreter is such
an ELF (one level), or a script with a line `-- ace: gui` or `# ace: gui` in `head`.

`open_file(path, &prog)` does it all: it reads the first 512 bytes of `path`, takes `exec`
from a regular file with `X_OK`, asks `gui` only when `exec`, and starts the program with
`posix_spawn` (`{prog, path}`, or `{path}` for `OPEN_SELF`) in a new process group. It
returns 0, or an errno: that of `open(path)`, or `posix_spawn`'s. `*prog` (if `prog` is not
`NULL`) is the program it tried (`path` for `OPEN_SELF`), `NULL` when `path` could not be
read. The caller reaps its children and shows the error.

## `<bookmarks.h>`

```c
#define BM_MAX       100
#define BM_TITLE_MAX 80
typedef struct bm_list bm_list;
bm_list *bm_new(void);
void bm_free(bm_list *l);
int bm_parse(bm_list *l, const char *text, size_t len);
char *bm_format(const bm_list *l, size_t *len);
int bm_load(bm_list *l, const char *path);
int bm_save(const bm_list *l, const char *path);
int bm_count(const bm_list *l);
const char *bm_url(const bm_list *l, int i);
const char *bm_title(const bm_list *l, int i);
char *bm_url_display(const char *url, char *out, size_t size);
int bm_add(bm_list *l, const char *url, const char *title);
int bm_rename(bm_list *l, int i, const char *title);
int bm_move(bm_list *l, int i, int delta);
int bm_delete(bm_list *l, int i);
```

The bookmarks of a program such as `ftpwin`: an ordered list of URL, title and description,
kept in a text file with one bookmark per line: `URL`, a tab, the title and, when there is
one, a tab and the description (`BM_DESC_MAX`, 160 bytes). A file without descriptions is
written back byte for byte. The list does not check
URLs (it does not know the scheme); the program reports a bad one when it opens it. The
dialog that edits the list is `ui_bookmarks_run` ([ui.md](gui/ui.md), `ACE_UI_BM`).

Functions return 0 (or the value named) and -1 with `errno` set. `EINVAL` is a bad index, an
empty URL, or a URL with a tab or a newline; `ENOMEM` is out of memory. Indexes count only
the good lines.

- `bm_new` makes an empty list (`NULL` and `ENOMEM` on failure); `bm_free` frees it (`NULL`
  is fine).
- `bm_parse` replaces the contents with the lines of `text`. Blank lines are dropped, and a
  `\r` before a newline is ignored, so a missing final newline and CRLF files are fine. A line
  without a tab, or with an empty URL, is kept in its place and written back as it was, but
  never counted or shown; so are good lines past `BM_MAX`. `bm_format` is the opposite: the
  file text, every line ending with `\n`, in `malloc`'d memory the caller frees (`*len` is its
  length).
- `bm_load` reads the file; a missing file is an empty list (0). A file over 64 KB is `EFBIG`
  and leaves the list empty. `bm_save` writes `PATH.tmp` and renames it over `PATH`, so a
  failure (a missing folder: `ENOENT`, a full card) leaves the old file in place.
- `bm_load_or_default(l, home_path, rom_path, &from_rom)` loads `home_path` like `bm_load`;
  when that file does not exist it loads `rom_path` (a default list shipped in ROM) instead,
  and `*from_rom` (may be `NULL`) says which. A missing `rom_path` too is an empty list and 0.
  Nothing is written: the program's next `bm_save` goes to `home_path`, so the user's file
  from then on holds the defaults plus any change. A `home_path` that exists but fails to
  load returns -1 with no fallback.
- `bm_desc` returns the description (`""` when there is none; `NULL` and `EINVAL` out of
  range); `bm_set_desc(l, i, desc)` sets it, with the same cleaning as a title (tab or
  newline becomes a space, cut at `BM_DESC_MAX` at a UTF-8 boundary); `""` clears it.
  `bm_add` makes a bookmark without a description; moving or deleting carries it along.
- `bm_count`, `bm_url` and `bm_title` read the list; `bm_title` is `""` for an empty title (the
  program shows the URL instead). `bm_url` and `bm_title` return `NULL` and `EINVAL` out of
  range.
- `bm_url_display` copies a URL with the password of its user info left out
  (`s://u:p@h/x` becomes `s://u@h/x`), for showing a bookmark on screen. Whatever the scheme,
  the authority is what follows `://` up to the next `/`, `?` or `#`. A URL without `://` or
  without user info is copied as it is. The copy is cut to `size - 1` bytes at a UTF-8
  boundary (`size` 0 writes nothing); it returns `out`.
- `bm_add` appends a bookmark (`ENOSPC` at `BM_MAX`, the list unchanged); `bm_rename` changes a
  title. In every title a tab or newline becomes a space, and the text is cut at
  `BM_TITLE_MAX` bytes, never inside a UTF-8 character.
- `bm_move(l, i, delta)` swaps bookmark `i` with its neighbor, `delta` -1 (up) or +1 (down);
  at an end it changes nothing and returns 0. Lines that were kept raw stay where they are.
  `bm_delete` removes bookmark `i`.

## `<b64.h>`

Base64 (RFC 4648, standard alphabet, with padding). Used by `ssh` (known hosts, key
fingerprints) and the [mail library](lib-mail.md).

```c
#define B64_LEN(n)  (((n) + 2) / 3 * 4)
size_t b64_encode(const uint8_t *p, size_t n, char *out);
long   b64_decode(const char *s, size_t n, uint8_t *out, size_t cap);
```

- `b64_encode` writes `B64_LEN(n)` characters and a NUL, so `out` needs `B64_LEN(n) + 1`
  bytes; it returns the length without the NUL.
- `b64_decode` decodes the `n` characters of `s`. Padding is optional. Any character
  outside the alphabet (white space too), a bad length or an `out` that is too small makes
  it return -1; otherwise it returns the number of bytes decoded.

## `<art.h>`

The built-in images (file icons, message-box icons, check mark...) come from the
[UI art sheet](formats.md#ui-art-sheet) as constants of this type:

```c
#define ART_TRANSPARENT 16
#define ART_INK 17
typedef struct { uint8_t w, h; const uint8_t *px; } art_image;   // w*h bytes, 0-17
int    art_fvb(const art_image *img, uint8_t ink, uint8_t *buf, size_t size);
size_t art_fvb_size(const art_image *img);
void   art_runs(const art_image *img, uint8_t ink,
                void (*run)(void *ctx, int x, int y, int len, uint8_t color), void *ctx);
```

- `art_fvb` writes an [FVB](formats.md#fvb-images) (format 0) of `img` into `buf`, ink
  pixels in color `ink` (0-15). The transparent color is the lowest of 0-15 the picture
  does not use (255, none, when no pixel is transparent). It returns the byte count
  (`art_fvb_size`), or -1 with `errno`: `ENOSPC` (`buf` too small), `EINVAL` (`ink` above 15,
  or all 16 colors used next to transparent pixels; the sheet's importer rules that out).
  Upload the result with `wm_upload` into a slot from `wm_image_alloc`.
- `art_runs` calls `run(ctx, x, y, len, color)` for each horizontal run of one drawn color,
  row by row, ink replaced by `ink`; transparent pixels are skipped. It draws small glyphs
  whose color changes with the state, with one line each.

The widgets of [`<ui.h>`](gui/ui.md) use these themselves; a program needs `<art.h>` only for
images it adds to the sheet.
