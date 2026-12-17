# 14.3h-j: the `web` program

## Goal
A GUI browser, `programs/wm/web/` (`/sys/wm/web`, `web [URL]`), on `sdk/http/` (14.3a-c) and
`ui_md`'s HTML view with forms (14.3d-g). Decisions and defaults: web.md "Web browser (14.3)".
The module file `.claude/modules/apps/web.md` exists; each subtask fills its Code map.

## Facts from the code
- A GUI program to copy the shape from: `programs/wm/mdview/` (a `ui_md` window, links, Back)
  and `programs/wm/help/`. Programs in `/sys/wm` are listed in `kernel/main/rom.cmake`
  (`program_sources_<name>`, `program_stack_size_<name>`).
- Settings: `ace_config_get/set("web", key, ...)` from `<ace/config.h>`, as the IDE does
  (`programs/wm/ide/ide.c:43-51`).
- Threads: C11 `<threads.h>` (`doc/developer/posix/threads.md`); the only user so far is
  `programs/tests/threadtest/`. The UI library is not thread-safe: only the main thread calls it.
- `ui_watch_fd(fd, POLLIN, cb, user)` and `ui_unwatch_fd` as in `programs/wm/ide/ide_run.c:461`.
- Start menu: `/sys/etc/start.menu` (`programs/wm/wm/wm_startmenu.c`, `doc/user/apps/gui/wm.md`).
- File dialog: `ui_file_dialog` (`doc/developer/gui/widgets.md`).

## 14.3h: window, loading pages, links, history (M-L, Opus)
1. Window: a toolbar (Back, Forward, Reload/Stop (one button that switches), Home, the address
   field), the `ui_md` view, a status line (loading host, bytes, errors, the hovered link if
   cheap). Menus: Page (Open Location Ctrl+L, Reload F5, Stop Esc, Quit), Go (Back Alt+Left,
   Forward Alt+Right, Home Alt+Home). Ctrl+R is kept for the reader view (14.3j).
2. Loading: one request at a time on a C11 thread running `http_run` (with a jar, see 14.3i,
   NULL here). The thread appends the body to a buffer (cap 4 MB: then it cancels with "page
   too large") and, at the end, writes one byte to a pipe the UI watches; the UI then reads the
   result struct (status, final URL, Content-Type, body or error message) under a mutex.
   Stop and a new load write to the request's cancel pipe and join the old thread first.
3. Showing: `text/html` (or no type and the body starts with `<`) through `ui_md_set_html`
   with the Content-Type's charset; `text/plain` as an HTML-escaped `<pre>`; `text/markdown`
   through `ui_md_set_text`; anything else: a message for now (downloads are 14.3i). HTTP
   errors (4xx/5xx) still show their page; a network error shows a small HTML error page
   naming the URL and the error. The window title is `ui_md_title` or the URL.
4. Links: `UI_LINK` targets resolve against the page's final URL with `url_resolve`;
   `#anchor` on the same page scrolls (`ui_md_scroll_to_anchor`); `mailto:` and other schemes:
   a status message. The address field shows the final URL after redirects.
5. History: 50 entries (URL, scroll position) for Back and Forward, as mdview keeps its own.
6. Settings (`[web]`): `home` (default `about:blank`, an empty page). `web URL` opens URL.
7. Tests: host tests of the pure parts (`programs/wm/web/test/test_web.c` in `make test`): the
   history, address resolution, the Content-Type split (type, charset). Board: `test/board/web.t`
   modelled on `ide.t`: usage, no WM (exit 1), then with the WM: start `httpd` on a free port
   serving a folder with `page.html` (`<title>Ace test</title>`), `web http://127.0.0.1:PORT/page.html`,
   and `wm list` shows the title; nothing on stderr.
8. Docs: `doc/user/apps/gui/web.md` (new page; `doc/README.md` and the GUI apps index). Code map.

## 14.3i: forms, cookies, downloads, search (M, Sonnet)
1. `UI_FORM`: resolve the action against the page URL; GET replaces the query with the data;
   POST sends it with `application/x-www-form-urlencoded`. The result is a normal load (history).
2. Cookies: one `http_jar` for the session, loaded from `/sd/etc/web/cookies.txt` at start
   (missing: empty; the folder made on save), saved after each load that changed it and at exit.
3. Downloads: a response whose type is not HTML, plain text or Markdown asks for a file with
   the file dialog (name from the URL, `url_filename`), then the thread streams the body to it
   (no 4 MB cap); progress in the status line; Stop removes the partial file.
4. Address field: text without a scheme and with a space, or without a dot, goes to
   `[web] search` (default `https://html.duckduckgo.com/html/?q=%s`, the words urlencoded);
   else `https://` is added when there is no scheme.
5. Tests: host tests of the form-to-request step (GET query replaced, POST body), the
   address-field rule, the download file name. Board `web.t`: a page with a GET form served by
   `httpd` can't be submitted from the battery (no clicks): COVERAGE "Checks by hand" gets
   submit by Enter and by button, a POST login form, a cookie kept across a restart, a download.
6. Docs: `doc/user/apps/gui/web.md`.

## 14.3j: reader view, Start menu, finish (S, Sonnet)
1. Reader view: Ctrl+R and a toolbar button toggle it for the current page: fetch
   `[web] reader` + the URL (default prefix `https://r.jina.ai/`) and show it with
   `ui_md_set_text`; the status line says "Reader view (r.jina.ai)". Links in it resolve
   against the original page's URL and leave reader view. A failure (rate limit, block) shows
   the service's own answer.
2. Start menu: "Web" in `/sys/etc/start.menu` (Internet group if there is one, else beside the
   other apps).
3. COVERAGE "Checks by hand": a real page (Wikipedia article), reader view of it, the look of
   tables and lists, a search from the address field.
4. Docs: `doc/user/apps/gui/web.md` (reader view, settings `home`, `search`, `reader`),
   `doc/user/configuration.md` (the `[web]` keys). `TASKS.md`: move 14.3 to Part 2; delete this plan file.

## Open
- Nothing.
