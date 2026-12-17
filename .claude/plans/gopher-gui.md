# 17.1d: `gopherwin`, the Gopher browser window (core)

## Goal
A window program that browses Gopher menus and text pages: address field, Back/Forward/Home/Reload/Stop, links followed by click or Enter, fetches that never freeze the window. Item actions beyond menus and text (search, downloads, telnet, `h`, Copy Link, Save Page As, Find) are 17.1e; bookmarks 17.1f.

Needs 17.1a (`sdk/gopher/`) and 17.1b (`gopher_md`).

## Decisions
- `.claude/modules/apps/gopher.md`, entry "Gopher GUI (17.1)": name, `ui_md` pages, Back/Forward, home page at start, the worker thread, Start menu.
- What the code needs beyond the entry:
  - `programs/wm/gopherwin/`: `gopherwin.c` (window, menus, navigation, status), `gopher_job.[ch]` (the fetch worker; no UI calls), `gopher_md.[ch]` (17.1b).
  - Usage: `gopherwin [URL]`; a bad URL or extra arguments: message on stderr, exit 2. No WM: `gopherwin: can't reach the window manager: ...`, exit 1 (same wording as `mdview`, `test/board/mdview.t`).
  - Start page: the URL argument, else `ace_config_get("gopher", "home", "gopher://gopher.floodgap.com/", ...)` as `programs/sh/gopher/gopher.c:87` does; it is fetched right after the window opens.
  - Window: 640 x 400 (smaller if the screen is), resizable. Top row: buttons Back, Forward, Home, Reload (it reads Stop while a fetch runs), then an address `ui_field` filling the rest; Enter in the field opens its text. Below: the `ui_md` view. Bottom: a status label (one line).
  - Title: the current URL as `gopher_url_format` gives it without the `gopher://` prefix, then ` - Gopher` (e.g. `127.0.0.1:5300/1/dir - Gopher`).
  - Worker (`gopher_job.h`):
    ```c
    typedef enum { GJ_PROGRESS, GJ_DONE, GJ_FAILED, GJ_CANCELLED } gj_kind;
    typedef struct { gj_kind kind; size_t total; } gj_msg;      // what the pipe carries
    typedef struct gopher_job gopher_job;
    // Start fetching u on a new thread (16 KB stack, joinable). *msg_fd gets the
    // pipe's read end: watch it, read whole gj_msg records. NULL and errno.
    gopher_job *gopher_job_start(const gopher_url_t *u, int *msg_fd);
    void gopher_job_cancel(gopher_job *j);     // writes one byte to the cancel pipe
    // After GJ_DONE / GJ_FAILED / GJ_CANCELLED: join the thread, close the
    // pipes. On GJ_DONE *data/*len (malloc'd, caller frees) and *truncated;
    // on GJ_FAILED err gets gopher_fetch's message ("HOST: reason").
    void gopher_job_finish(gopher_job *j, char **data, size_t *len, int *truncated, char *err, size_t err_size);
    ```
    The thread runs `gopher_fetch` with `gopher_mem_sink`; its `progress` callback writes a `GJ_PROGRESS` at most every 16 KB. One job at a time: opening a URL while one runs cancels it, waits for its last message, finishes it, then starts the new one.
  - A finished answer: `gmd_utf8`, then `gopher_page_parse` (`GOPHER_PARSE_MENU` for type 1 and 7 answers, `GOPHER_PARSE_TEXT` for type 0), then `gmd_menu`/`gmd_text`, then `ui_md_set_text`. The parsed page is kept with the history entry (`gopher_hist_push`, which owns it and drops content over `GOPHER_HIST_MEM`); Back with a dropped page fetches it again.
  - History: two `gopher_hist_t` (back, forward); an entry's `pos.line` holds `ui_md_scroll` (pixels; `sel` unused, -1). Back pushes the current page to forward; opening a new URL clears forward.
  - Links: on `UI_LINK`, parse the target with `gopher_url_parse`; by `gopher_type_action`: MENU and TEXT open in place; every other action, for now, says "not yet: TYPE" on the status line (17.1e fills them in).
  - Status: `Loading HOST... N KB`, `N items` / `N lines` when done (plus `, cut at 1 MB`), `Stopped`, or the error message. Each fetch also logs one line to stderr (`gopherwin: URL: N bytes` or `gopherwin: URL: error`), for the board test and the WM's log.
  - Menus: File (Open URL... Ctrl+L focuses the address field and selects it; Quit Ctrl+Q), Edit (Copy Ctrl+C, Select All Ctrl+A, through `ui_widget_edit` as `mdview.c` does), Go (Back Alt+Left, Forward Alt+Right, Home Alt+Home, Reload Ctrl+R, Stop Esc; Back/Forward greyed when empty), Help (Gopher Help opens `/sys/wm/help` on `user/apps/gui/gopher.md`, as `mdview.c`'s `MDV_HELP`). Backspace in the page view also goes Back.
  - `UI_LOST` needs nothing (no images).
  - Stack: `set(program_stack_size_gopherwin 32768)` in `kernel/main/rom.cmake`; check the high-water mark on the board and note it in the module file.

## Steps
1. `gopher_job.[ch]` and a host test `programs/wm/gopherwin/test/test_gopher_job.c`: a loopback server thread (like `sdk/http/test/test_http_client.c`) answering a menu; check PROGRESS then DONE with the bytes; a server that stalls, then `gopher_job_cancel`: CANCELLED within 1 s; a refused port: FAILED with a message naming the host. Entry in `test/host.mk`.
2. `gopherwin.c` as above; `rom.cmake`: `set(program_sources_gopherwin ${ACE_UI_MD} ${ACE_GOPHER})` plus the program's own sources the way `programs/wm/mdview` is listed (follow its entry, `kernel/main/rom.cmake:108`), and the stack size.
3. Start menu: in `programs/etc/start.menu`, a new `[Internet]` section after `[Accessories]` with `Gopher = /sys/wm/gopherwin`.
4. Board test `test/board/gopherwin.t` (`% needs card`, modeled on `mdview.t` for the WM and on `gopher.t` for the `nc -l` loopback server):
   - usage: `gopherwin a b` exits 2; without the WM, exit 1 with the message.
   - with the WM: serve a menu with `nc -l 5300 < MENU > REQ &`, spawn `gopherwin gopher://127.0.0.1:5300/1/dir` with stderr to a file, wait 2 s; `wm list` shows `127.0.0.1:5300/1/dir - Gopher`; `REQ` holds `/dir\r\n`; the log has `gopherwin: gopher://127.0.0.1:5300/1/dir: N bytes`.
   - a refused port: the log has the error line and the window stays.
   - the WM refused nothing (as `mdview.t` ends).
   - Add the file to `.claude/COVERAGE.md` and its hand checks to "Checks by hand": floodgap's menus, ASCII art lining up, Back/Forward keep the scroll, Stop during a slow fetch, resize, Tab between links.
5. Docs: new `doc/user/apps/gui/gopher.md` (what it does, how to use it, the toolbar, menus and keys, the setting `gopher.home`, limits: 1 MB per page, 32 pages back), following `.claude/DOCUMENTATION.md`; link it from `doc/README.md`, `doc/user/apps/gui/README.md` and `doc/user/network.md` (its program table, next to `gopher`). The Help app reads `/sys/doc/` from `doc/`: check the page shows there.
6. `.claude/modules/apps/gopher.md`: Code map entries for `gopherwin.c`, `gopher_job.[ch]`, the tests, the `rom.cmake` lines and the stack's high-water mark.

## Open
- Window size 640 x 400 and the 16 KB worker stack are provisional (OPEN_QUESTIONS "Gopher GUI (17.1)").
