# Plan: task 8.10, gopher client

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md` and the socket sections of
`syscalls.md`; follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 8.10 implemented in `TASKS.md`.

**Needs 8.8 (sockets) and 8.4 (`nc`, for the board tests) developed first;
8.9 (`telnet`) for the telnet item types** (`.claude/plans/sockets.md`,
`netutils.md`, `telnet.md` while they are not). This plan uses only what
they give: TCP sockets, non-blocking `connect` then `poll` POLLOUT and
`SO_ERROR`, `send`/`recv`, `getaddrinfo`, `poll` on a socket and stdin;
termios and `ioctl(TIOCGWINSZ)`; `posix_spawnp`/`waitpid`; `<ace/config.h>`.
No kernel change is planned; if one turns out to be needed, ask first.

## Goal

`gopher [URL]` in `/sys`: a full-screen Gopher (RFC 1436) browser for the
real screen (gopher.floodgap.com, sdf.org, Veronica-2 search), plus
`gopher -p URL`, a batch mode that prints one item to stdout for scripts,
pipes and the board battery.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Full-screen browser**, lynx/VF-1-like: menu on screen, a cursor moved
   with the arrow keys, Enter follows, Backspace goes back, text documents
   paged in place.
2. **Written in C**, our own, like `nc`/`telnet`: a pure, host-tested part
   (URLs, menu parsing, the text and line buffers, history) and a thin I/O
   and screen part. Not Lua (would need 8.13 and Lua's memory per run).
3. **Item types handled**: `1` menu, `0` text, `i` info (shown, not
   selectable), `3` error (shown as text), `7` search (a query prompt),
   binaries `9` `g` `I` `5` `s` `d` (downloaded to a file), `h` (the URL
   shown on the status line, no HTTP), `8`/`T` (runs `telnet host port`
   with the browser suspended), `2` CSO (shown as unsupported). Unknown
   types are shown, and opening one says so.
4. **Start page**: the URL argument, otherwise the config key `gopher.home`,
   whose built-in value is `gopher://gopher.floodgap.com/`. No bookmarks yet.
5. **Batch mode `-p URL`**: fetches one item and writes it to stdout: a menu
   formatted as text lines, text as is (the ending `.` line removed), anything
   else raw. Gives the board battery something to check.

## Behavior (Claude's choices)

### URLs

`gopher://host[:port]/[T[selector]]` (RFC 4266): `T` is the item type, the
rest the selector, percent-decoded (`%09` is a tab: what follows is a search
query, as RFC 4266 says). Also accepted: no `gopher://` (`sdf.org`,
`sdf.org/1/users`), and no path (type `1`, empty selector). Port 1..65535,
default 70. Another scheme (`http://...`): `gopher: URL: not a gopher URL`.
Shown back always in the full `gopher://` form, with tab, CR, LF, `%` and
spaces percent-encoded.

### Fetching

- `getaddrinfo(host, port, {AF_UNSPEC, SOCK_STREAM})`, then each address in
  turn: non-blocking connect, `poll` POLLOUT, `SO_ERROR`. A 10 s connect
  timeout per address and 30 s of silence while reading count as failure
  (`timed out`).
- Send `selector CR LF` (search: `selector TAB query CR LF`), read until the
  server closes.
- Menus and text: at most 1 MB kept (PSRAM); past it, the rest is dropped and
  the status line says `truncated at 1 MB`. A lone `.` line ends the item
  (the rest is ignored); a leading `..` becomes `.`. Line ends `CR LF` or
  `LF`. Tabs in text expand to 8 columns.
- Interactive: while fetching, the status line shows `Fetching HOST...` and
  a byte count; **any key cancels** (the poll loop watches stdin too), back
  to the page that was shown.
- Binaries: prompt `Save as: NAME` (default: the last `/` component of the
  selector, or `gopher.out`; in the current directory; editable; Esc
  cancels). An existing file asks `Overwrite NAME? (y/n)`. Bytes are written
  straight to the file as they arrive (no size limit); the status line ends
  with `Saved NAME (N bytes)`, or the error, with the partial file removed.

### Menu lines

Each menu line is `type display TAB selector TAB host TAB port` (extra
fields, e.g. Gopher+ `+`, ignored). A line without the tabs is shown as an
info line (lenient: many servers are sloppy). Display text: control bytes
dropped; cut to the screen width counting UTF-8 characters (`<ace/utf8.h>`),
so a multibyte character is never split. Labels shown in the menu (also the
`-p` output):

| type | label | | type | label |
|---|---|---|---|---|
| `1` | `[DIR]` | | `9` `5` `d` | `[BIN]` |
| `0` | `[TXT]` | | `g` `I` | `[IMG]` |
| `7` | `[ ? ]` | | `s` | `[SND]` |
| `h` | `[WWW]` | | `8` `T` | `[TEL]` |
| `3` | `[ERR]` | | `2` | `[CSO]` |
| `i` | blank (6 spaces) | | other | `[ x ]` (`x` the type) |

The table is data (one array of type, label, action), not a switch.

### Screen

Alternate screen on start (`ESC [?1049h`), off on every exit (`?1049l`);
termios saved and set raw (`ICANON`, `ECHO`, `ISIG`, `ICRNL` off, `VMIN` 1,
`VTIME` 0) and restored on every exit path; cursor hidden while browsing,
shown at a prompt. Size from `TIOCGWINSZ` (80x24 if it fails), rechecked
each second through the poll timeout (no SIGWINCH): a change redraws.

- Row 1: the page's URL, inverse video, cut on the left with `<` if too long.
- Rows 2..N-1: the page.
- Row N: the status line: messages, prompts, or the key help
  (`↑↓ move  ⏎ open  ⌫ back  g go  q quit`, in ASCII if the UTF-8 arrows are
  not in the card's subset: check `~/prj/fortuna-graphics-card/doc/modules/terminal.md`).
- Menus: the selected item in inverse video; info lines skipped by the
  cursor. Text: plain, wrapped at the screen width (wrapping at display time,
  so a resize rewraps), no cursor.
- Colors: labels dim/colored (a 16-color ANSI color, the card supports them);
  keep it to one or two colors.
- Redraw the whole page area on each change (simple; the UART at its speed
  makes this the cost to watch: if it flickers or lags on the real screen,
  redraw only the two changed lines on a cursor move).

### Keys

Arrows come as `ESC [ A` etc.; a lone Esc is told apart by a short wait
(20 ms, as sh/neatvi do on the UART).

| key | action |
|---|---|
| ↑ ↓, `k` `j` | menu: previous/next selectable item (scrolls); text: one line |
| PgUp PgDn, `b` Space | one screen |
| Home End, `<` `>` | top, bottom |
| Enter, →, `l` | open the selected item |
| Backspace, ←, `h` | back (history); at the first page, nothing |
| `g` | prompt `URL: ` and go |
| `r` | reload the page |
| `i` | show the selected item's URL on the status line |
| `/` `n` | find text in the page (case-insensitive), next match |
| `q`, Ctrl-C, Ctrl-D | quit |

Prompts (URL, search query, save name, find) are a one-line editor on the
status line: printable characters, Backspace, Enter, Esc cancels. No
history, no cursor movement.

### History

A stack of pages, at most 32 (the oldest dropped). Each entry keeps the URL,
the selected item and the scroll position; the page content is kept too,
so going back is instant, while the total stays under 2 MB (older entries
then drop their content and are fetched again when reached). Search results
are pages like any other (their URL holds the query).

### Telnet items

`8`/`T`: the status line asks `Telnet to HOST:PORT? (y/n)` (shows the
selector, often a login name, as `login: SELECTOR` when not empty). On `y`:
leave the alternate screen, restore termios, `posix_spawnp("telnet", host,
port)`, `waitpid`; then back to raw and the alternate screen, redraw. Spawn
failure (no `telnet`): the error on the status line.

### Batch mode

`gopher -p URL`: one fetch, no termios, no alternate screen, no history.
- Menu: one line per item, `LABEL DISPLAY` (label from the table, info lines
  with the blank label), then for selectable items a tab and the item's
  `gopher://` URL. (Scriptable: `cut -f2` gives the URLs.)
- Text: the lines, `..` unescaped, the `.` line removed, `\n` endings.
- Anything else (binaries, `h`, `8`...): the raw bytes the server sent.
- Search (`7`): the query must be in the URL (`%09query`); without one,
  `gopher: URL: search needs a query`, exit 1.
- Exit 0; lookup/connect/read failures `gopher: HOST: <reason>`, exit 1.

### Usage and errors

`gopher [URL]` or `gopher -p URL`. Another option or too many arguments:
`usage: gopher [-p] [url]` on stderr, exit 2. A bad URL at start: the error
on stderr, exit 2 (interactive and batch). In the browser, every failure
(lookup, connect, timeout, a server's type `3` reply, a bad `g` URL) goes on
the status line and the page stays as it was; the first page failing leaves
an empty page with the error, so `g` or `q` still work. Exit 0 on `q`.

## Structure

- `programs/gopher/gopher_url.c`/`.h`: parse and format URLs (pure).
- `programs/gopher/gopher_menu.c`/`.h`: parse a fetched buffer into menu
  items or text lines (`.`/`..` handling, CR LF, truncation flag), the type
  table, the `-p` formatting of a menu, text wrapping for a width (pure).
- `programs/gopher/gopher_hist.c`/`.h`: the history stack and its memory cap
  (pure).
- `programs/gopher/gopher_net.c`/`.h`: lookup, connect with timeout, send the
  request, read into a buffer or a file, with a "cancel if stdin is
  readable" flag.
- `programs/gopher/gopher_ui.c`/`.h`: termios, alternate screen, drawing,
  keys, prompts, the browse loop.
- `programs/gopher/gopher.c`: arguments, config, batch mode, start.
- Split is a guide: merge `gopher_hist` into another file if it stays tiny.
  Keep each file under ~400 lines.
- `rom.cmake` picks the folder up by itself (as `nc`).
- `programs/etc/system.conf`: a `[gopher]` section with `home =
  gopher://gopher.floodgap.com/` and a one-line comment.

## Steps

1. `gopher_url`, `gopher_menu`, `gopher_hist` and the host test
   `programs/gopher/test/test_gopher.c` (one file or one per part), wired
   into `kernel/Makefile`'s `test` target like `nc`'s and `telnet`'s.
2. `gopher_net` and `gopher.c` with batch mode first; board-check `-p`
   against `nc` (below).
3. `gopher_ui`: the browser. Try it through `kernel/tools/kshell-drive.sh`
   for a smoke test (start, `q`) if it helps; the real check is step 6.
4. `system.conf` `[gopher]`; docs: `programs/README` (the `/sys` listing), a
   short "gopher" paragraph in `.claude/modules/kernel/networking.md` next to
   the telnet one (or `modules/apps/gopher.md` if it grows).
5. Board: `test/board/gopher.t` (below). Full battery once, commit with
   `Decisions:`/`Open questions:`, push, remove the lock, delete this plan,
   check 8.10 in `TASKS.md`.
6. Ask Andre to try it on the real keyboard and screen with Wi-Fi:
   gopher.floodgap.com (menus, a long text, Veronica-2 search), a binary
   download, a `[TEL]` item, back through several pages, a resize (font or
   resolution change) while browsing, cancel a slow fetch, non-ASCII text.

## Tests

Host (`make test`):
- URLs: full form; no scheme; no path; port; type only; percent-decoding and
  `%09` query; bad port (0, 70000, letters); other scheme; formatting back
  (round trip, special characters encoded).
- Menus: a normal line; extra Gopher+ fields; a line without tabs → info;
  CR LF and LF; `.` ends the item (lines after ignored); `..` → `.`; a last
  line without an ending; empty input; truncation flag at the cap.
- Type table: each label, an unknown type → `[ x ]`.
- `-p` formatting of a small menu (exact text).
- Text: tab expansion; wrapping at 80 and at 40 columns, a UTF-8 line not
  split inside a character; display text with control bytes cleaned.
- History: push/pop keeps the selection and scroll; 33 pushes drop the
  oldest; past the memory cap old entries lose their content but keep URL,
  selection and scroll.

Board, `test/board/gopher.t` (loopback, Wi-Fi not needed; `nc` serves a
file, as `telnet.t`/`net.t`: writable directory, `sleep 1` after starting a
listener; byte checks through `od -An -tx1`):
- Menu: a file with three lines (`i`, `0`, `1`) and a `.` line, served by
  `nc -l 5200 < MENU > REQ &`; `gopher -p gopher://127.0.0.1:5200/1/dir`
  prints the expected lines with the URLs; `REQ` holds `/dir` CR LF.
- Text: `..` unescaped, the `.` line gone, `? 0`.
- Search: `gopher -p 'gopher://127.0.0.1:5202/7/s%09hello'` sends
  `/s` TAB `hello` CR LF.
- Binary: bytes including `0d 0a 2e 0d 0a` come out unchanged with type `9`.
- Errors: `gopher -p` with no URL, `gopher -x`, a bad port → `? 2`;
  unknown host, refused port → `? 1` with the `gopher: ...` line.
- The full-screen browser is not covered by the battery: left to step 6.

## Open (record in OPEN_QUESTIONS if still open after development)

- Bookmarks (decision 4 leaves them out): a gopher-menu file on the card,
  `a` to add, `B` to open, if Andre wants them later.
- Gopher+ and TLS gopher (`gophers://`, after 8.11) are not handled.
- Latin-1 text shows as replacement characters (the card's terminal is
  UTF-8); converting Latin-1 that isn't valid UTF-8 could come later.
- `h` items only show the URL; once 8.5 `fetch` exists, offering to run it
  (as with `telnet`) is a small step.
- A `gopher` killed from kshell leaves the terminal raw and on the alternate
  screen, unless the kernel resets them on process exit (same question as
  `telnet`'s and `ping`'s).
- Image items could one day be shown with the graphics card (`<ace/gpu.h>`);
  today they are only saved.
