# Web browser `web` (task 17.5)

A GUI web browser in the Start menu's `[Internet]` group: pages through the document view's HTML
(`ui_view_set_html`, 17.3), forms through `UI_FORM`, images, cookies, bookmarks, and Back/Forward
from memory. It replaces 14.3's `web` (removed in 48b938a). Network side: `sdk/http/`
(`modules/apps/http.md`). Behavior goes in `doc/user/apps/gui/web.md` (written by 17.5c1).
Plans: `web-browser.md` (17.5c1-e2).

## Code map

(Written by 17.5c1 and extended by each later 17.5 subtask.) All in `programs/wm/web/`:
- `web.c`: the window, toolbar, menus, history, status line with progress (250 ms timer), the `web: timing` line, `gemini://` links and addresses spawn `/sys/wm/gemini`.
- `web_load.[ch]`: the request job on its own thread (pool, gzip, stages and byte count read by the UI, timings).
- `web_img.[ch]` (17.5d): the page's pictures: UI_IMAGE requests, a queue of at most 40, two jobs at a time (no cookie jar: it is not thread-safe), pictures converted on the view's worker (`ui_view_set_image_data`; `web_img_done` from `UI_IMAGE_DONE` counts and fills the cache, 18.16.7b), the `web: images` line. `web_cache.[ch]`: the converted pictures by URL and box, LRU by bytes (512 KB, 64 entries); host test `test/test_web_cache.c`. An address that is a picture: `show_body` shows `web_image_html` and hands the bytes over with `web_img_give`. Board fixture server: `programs/tests/webserv.lua`.
- `web_pages.[ch]` (17.5e1): the page cache for Back/Forward (10 pages, 1 MB, LRU, keyed by the history entry's `id`; `web_pages_retain` frees those a new visit dropped); host test `test/test_web_pages.c`. `web.c`: `show_body`, `keep_page`, `show_from_memory` (`web: memory URL` line on stderr).
- `web_util.[ch]`: pure helpers (addresses, `web_resolve`, history with entry ids, forms); host test `test/test_web.c`.
- `web_marks.[ch]` (17.5e2): the Bookmarks menu glue, copied from `gopher_marks` (`$HOME/.web-bookmarks`, ROM defaults `/sys/etc/web/bookmarks`, the file `programs/etc/web/bookmarks`, 17.5f). `web.c`: `view_source` (page cache body, else `app.src`, to `/tmp/web-source-PID.html`, Notepad; unlinked at quit), Find (`ui_view_find`), `open_other` (gemini:// and gopher:// spawn their windows), bookmark handlers.
- Built with `uiview` and `z` shared libraries plus `ACE_HTTP_ONLY` and the `image` library (`kernel/main/rom.cmake`); stack 32 KB (not yet measured).

## Decisions

- **2026-12-19, Web browser (17.5).** (Andre, planning interview.)
  - **14.3's design stands** (`git show 48b938a^:.claude/modules/apps/web.md`, "Web browser
    (14.3)", 14.3h, 14.3i, 14.3j): rendering on the Ace, no proxy; requests on a thread; the
    address bar takes a URL or words (`[web] search`, DuckDuckGo html); GET and urlencoded POST;
    downloads as a second request through the Save dialog; cookies in Netscape format in
    `/sd/etc/web/cookies.txt`; reader view (Ctrl+R, `[web] reader`); 4 MB per page (after
    inflating), 10 redirects, User-Agent `Mozilla/5.0 (compatible; AceWeb/1.0)`. Its code comes
    back: `web_util` and its host test as they were, `web_load` reworked into a job on
    gopherwin's pattern (`gopher_job`: thread, message pipe to the UI, cancel pipe).
  - **Why it is redone: loading felt very slow.** The network does ~200 KB/s over HTTPS (16.56),
    so the time went elsewhere too: a new connection and TLS handshake per request, no
    compression, nothing shown until everything arrived. Andre chose to plan the fixes now rather
    than measure first: keep-alive and gzip in `sdk/http` (http.md "Keep-alive, gzip and cookies
    (17.5)"), text first then images, progress per stage on the status line, and a timing line
    per page on stderr (DNS, connect, TLS, first byte, download, inflate, parse+layout, images)
    to find what stays slow.
  - **Instant Back/Forward** (Andre added it to v1): the last 10 pages' HTML (inflated) stay in
    memory, 1 MB in all; Back sets it again and restores the scroll, without the network. A page
    from a POST is kept too, so Back never posts again. Evicted pages are fetched again (with GET
    after a POST, as 14.3i). Converted images are cached by URL (512 KB), so Back shows them too.
  - **Images:** fetched after the text is shown, in page order, 2 at a time on the keep-alive
    pool; at most 40 per page and 1 MB per file; the formats of `<image.h>`, else `[alt]`.
    View > Load Images and `[web] images` (default yes).
  - **v1 also has** bookmarks (`$HOME/.web-bookmarks`, shared list and Organize dialog, Ctrl+B),
    Find (Ctrl+F, `ui_view_find`), View Source (the page's HTML in `notepad`, through a temp file),
    and Gopher both ways: `gopher://` links open `gopherwin URL`; gopherwin's `h` items open
    `web URL` (until now they were copied to the clipboard).
  - **Later, own tasks:** tabs, history kept across sessions, a cookie manager.
  - **Name** `web` (`programs/wm/web/`, `/sys/wm/web`), Start menu `[Internet]` > Web.
- **2026-12-19, Default bookmarks (17.5f).** (Andre.) A ROM data file `/sys/etc/web/bookmarks` (`bookmarks.h` format) is loaded when `$HOME/.web-bookmarks` does not exist; the first change saves to `$HOME`, so deleted defaults stay deleted. Why: the list is data, not code, and changes without rebuilding `web` (rejected: compiled into `web.c`; a fixed "Suggested" submenu). The list: simple-HTML sites that look good without CSS or JavaScript, English news, one Brazilian news site in Portuguese and one Linux news site (plan `web-bookmarks.md`).
- **2026-12-21, Pictures convert on the view's worker (18.16.7b).** (Andre.) `web_img` `show` hands the bytes to `ui_view_set_image_data`; `web_img_done` (from `UI_IMAGE_DONE`) fills the cache and the counts, and the `images` summary waits for the last conversion. The conversion list is capped at `WEB_IMG_MAX`; past it a picture is shown but not cached. Why: as for wiki (18.16.6, entry in `document.md`).

## Open questions
