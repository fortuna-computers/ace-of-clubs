# Plan: the web browser `web` (17.5c1-e2)

Goal: a GUI browser in `[Internet]` that shows pages soon, keeps Back/Forward instant and says
what it is waiting for. Decisions: web.md "Web browser (17.5)" (and 14.3's, which it keeps);
the network side is http.md "Keep-alive, gzip and cookies (17.5)", built by plan `web-http.md`.

Needs: 17.5a-b (pool, gzip, jar) and 17.3f (`UI_FORM`, `ui_view_submit`, plan `html-forms`).
Read first: `doc/developer/gui/ui-view.md` (HTML, images, `UI_IMAGE`, find), gopherwin as the
pattern (`modules/apps/gopher.md` Code map: `gopherwin.c`, `gopher_job.[ch]`, `gopher_marks`),
and 14.3's code: `git show 48b938a^:programs/wm/web/<file>` for `web.c` (689 lines),
`web_load.[ch]`, `web_util.[ch]`, `test/test_web.c`, and `48b938a^:test/board/web.t`,
`48b938a^:doc/user/apps/gui/web.md`. Replace every `ui_md` name with today's `ui_view` one.

Docs (DEVELOP): new `doc/user/apps/gui/web.md` (from 14.3's, updated) and its line in
`doc/README.md` and `doc/user/apps/gui/README.md`; the `[web]` keys in
`doc/user/configuration.md` (14.3j put them there: `search`, `home`, `reader`; new: `images`);
`doc/user/apps/gui/gopher.md` (17.5e2: `h` items open the browser). Module file
`modules/apps/web.md`: each subtask adds its files to the Code map.

## 17.5c1 Window, loading, progress, timing. Effort M.

0. (Asked by 17.19d) A `gemini://` link or address spawns `/sys/wm/gemini URL`, as `gopherwin` does.

1. Restore `programs/wm/web/web_util.[ch]` and `test/test_web.c` (+ its `test/host.mk` entry)
   unchanged, except `ui_md` names in comments. Restore `web_load.[ch]` and change it:
   - `http_req` gets the pool (`http_pool_new(2, 30)`, owned by the window, freed at quit),
     `gzip = true`, and the jar (17.5c2 wires the jar; pass NULL here).
   - Progress: the job keeps an atomic stage (`WEB_ST_CONNECT`, `WEB_ST_TLS`, `WEB_ST_WAIT`,
     `WEB_ST_BODY`, `WEB_ST_DONE`) and byte count, set from `http_req.on_trace`'s `* ` notes
     ("Connected to" -> TLS for https else WAIT; "TLS:" -> WAIT; first `on_line` -> BODY). The
     UI reads them from a 250 ms `ui_timer` while a job runs (no extra messages).
   - Timing: the job records `clock_gettime(CLOCK_MONOTONIC)` at start, connected, TLS done,
     first byte and end; `web_result` gets them (ms) plus the wire bytes and `inflated`.
2. `web.c`: the window from 14.3h on today's widgets: toolbar (Back, Forward, Reload, Stop,
   Home, the address field), the `ui_view`, the status line; menus File (Open Address Ctrl+L,
   Quit), View (Reload, Stop), Go (Back Alt+Left, Forward Alt+Right, Home). Navigation and
   history as 14.3 (`web_hist`, fragments scrolled to after the load, errors as an error page
   and a history entry, `ui_view_title` + " - Web" as the window title). HTML pages through
   `ui_view_set_html(body, len, charset)`; text and Markdown as 14.3 (`web_kind_of`).
3. Status line while loading: "Connecting to HOST...", "TLS handshake...", "Waiting for
   HOST...", "Loading 120 KB (95 KB/s)"; after: "Done: 120 KB in 1.8 s" (+ " (gzip, 31 KB
   sent)" style note for inflated pages: show the wire size).
4. Timing line on stderr per page, one line, for the log and the battery:
   `web: timing URL connect=Nms tls=Nms first=Nms body=Nms (W KB wire, B KB) layout=Nms`
   where layout is `ui_view_set_html`'s own duration on the UI thread. (17.5d appends
   `images=N/Nms` on a second line when the images finish.)
5. `kernel/main/rom.cmake`: `program_sources_web ${ACE_UI_VIEW} ${ACE_HTTP}` (+ dedupe), stack
   32 KB as 14.3 (measure with the stack watermark and note it in the Code map; the job thread
   keeps `main`'s size as 14.3h). Start menu: `Web = /sys/wm/web` in `[Internet]`
   (`programs/etc/start.menu`).
6. `doc/user/apps/gui/web.md` (loading, progress, the toolbar and keys), module file Code map.

Tests: host `test_web` (as restored, green). Board `test/board/web.t` from 14.3h's: usage
(exit 2), a bad scheme (exit 2), no WM (exit 1), then the one-shot Lua loopback server: the
window title is the page's `<title>` + " - Web", the server saw `Accept-Encoding: gzip`
(the server logs its header lines), stderr has a `web: timing` line, nothing refused by the WM.
Hand check (COVERAGE "Checks by hand", `web.t`): Wikipedia's front page and
`https://html.duckduckgo.com/html/?q=ace` load; copy the timing lines into the commit message.

## 17.5c2 Forms, cookies, downloads. Effort M.

1. `UI_FORM` (`ui_view_submit`) -> `web_form_request(page, action, method, data, data_len)`
   -> a job (GET or POST); multipart refused with a status-line message (17.3's rule).
2. Cookie jar: `http_jar_load` from `/sd/etc/web/cookies.txt` at start (missing file is fine),
   passed in every request, saved after each page load (14.3i). The jar is touched by one job
   at a time: images (17.5d) share it, so guard it with a mutex in `web_load` or give images
   no jar (pick: images get the jar under the mutex; trackers aside, some sites need cookies
   for images).
3. Downloads as 14.3i: a type `web` does not show stops at the headers (`download`), the Save
   dialog asks, the same request runs again into the file, progress on the status line.
4. Doc: forms, cookies, downloads sections of `web.md`.

Tests: host `test_web` already covers `web_form_request` and `web_download_name`. Board
`web.t`: the loopback server sets a cookie on the first page; `web` quits; the cookie file
holds it (a persistent cookie, `Expires` in the future). The battery cannot press keys in a
window (COVERAGE `ftpwin.t`), so forms and downloads are hand checks: DuckDuckGo search from
the address bar and from its own form, a site login kept across a restart of `web`, download
of a `.zip`.

## 17.5d Images and the image cache. Effort M.

1. `UI_IMAGE`: resolve `src` against the page URL (`web_resolve`); `http:`/`https:` only
   (`data:` and others -> `ui_view_image_failed`; see Open). Answer at once from the image cache
   when present. Else queue `{index, url, max_w, max_h}`; past 40 on the page, fail the rest.
2. After the page is laid out, run the queue in page order, 2 jobs at a time (`web_load` jobs
   in memory mode, 1 MB cap, same pool and jar). On each result: `img_convert(data, n, max_w,
   max_h, bg, ...)` on the UI thread (as gopherwin's `on_image`), `ui_view_set_image`, put the
   FVB in the cache; a failure or a non-image type -> `ui_view_image_failed`. Status line
   "Images 3/12" while it runs.
3. A new page (link, Back, Stop, Reload) cancels the image jobs and drops the queue (answers to
   an old page are ignored by the view anyway).
4. Image cache (`web_cache.[ch]`, pure, host-tested): key = absolute URL + max_w x max_h,
   value = FVB bytes; LRU by bytes, 512 KB budget; an entry over the budget is not kept.
5. View > Load Images (check item) and `[web] images` (default yes): off -> every request is
   answered `ui_view_image_failed` (shows `[alt]`); turning it on reloads the page from the
   page cache (17.5e1) or the network.
6. The second timing line: `web: images URL N ok, N failed, N cached in Nms`.

Tests: host `test_web_cache.c` (hit, miss, LRU eviction by bytes, oversize entry refused, same
URL two sizes are two entries, free). Board `web.t`: the loopback server serves a page with
one PNG (a fixture FVB-sized PNG under `test/board/fixtures/` or written by Lua) and logs both
requests on **one** connection (keep-alive works end to end); the images timing line says
`1 ok`. Hand: Wikipedia article with pictures; look and order in COVERAGE.

## 17.5e1 Instant Back/Forward, reader view. Effort M.

1. Page cache (`web_pages.[ch]`, pure, host-tested): entries tied to history entries (add an
   `id` to `web_hist_entry` if it has none) with the inflated body, its length, content type,
   charset and final URL; at most 10 entries and 1 MB in all, LRU; a body over 1 MB is not kept.
2. Back/Forward: a cached entry is shown at once (`ui_view_set_html`, then
   `ui_view_set_scroll` to the saved scroll, images from the image cache or fetched as 17.5d);
   status "From memory". Not cached: fetched (GET after a POST, as 14.3i). Reload always fetches
   and replaces the entry. A POST result is cached like any page.
3. Reader view as 14.3j (Ctrl+R; `[web] reader`, default `https://r.jina.ai/`), Markdown through
   `ui_view_set_markdown`; reader pages are not put in the page cache.
4. Doc: Back/Forward from memory, reader view.

Tests: host `test_web_pages.c` (put/get by id, LRU by count and by bytes, oversize refused,
a history entry dropped by a new visit after Back frees its page). Board: hand checks (Back
after three pages shows the first at once, scroll restored; Back over a search result page
does not post again).

## 17.5e2 Bookmarks, Find, View Source, Gopher links. Effort M.

1. Bookmarks: `web_marks.[ch]` copied from `gopher_marks` (`$HOME/.web-bookmarks`, Bookmarks
   menu, Add Ctrl+B with `ui_view_title` as the default title, Organize through
   `ui_bookmarks_run`; `ACE_UI_BM` in the recipe).
2. Find: Edit > Find... Ctrl+F, Find Next F3, as gopherwin (`ui_find_req`, `ui_view_find`).
3. View Source: File > View Source writes the current page's body (from the page cache, else the
   last result) to `/tmp/web-source-PID.html` and spawns `notepad PATH` (spawn as gopherwin's
   `spawn`, `gopherwin.c:147`). The file is removed when `web` quits.
4. Gopher: a `gopher://` link or address spawns `gopherwin URL`. In gopherwin, an `h` item
   whose selector starts with `URL:` (`gopherwin.c:640`) spawns `web URL` instead of copying it;
   the copy stays as Copy Link in its menu if it has one (else drop it). `doc/user/apps/gui/
   gopher.md` updated.
5. Doc: bookmarks, Find, View Source, Gopher sections.

Tests: board `gopherwin.t` still green (its `h` item check, if any, now expects a spawned
`web`: check `wm list` for a "Web" window); the rest are hand checks (COVERAGE `web.t`).

## Open
- `data:` image URIs fail for now; base64 decoding is in `sdk/util/` once 17.4a moves `b64`
  there. Add when 17.4a is done (small task).
- Stages come from `on_trace`'s `* ` notes, so lookup and connect are one number. If that text
  proves fragile, an `on_stage` callback in `http_req` is an interface change (ask Andre).
- `<base href>` is ignored (links resolve against the page URL), as 14.3.

Note (17.15g1): `UI_LINK`'s argument is a `const ui_view_link *` (`->target` is the string, plus `mods` and `button`), not a `const char *`.
