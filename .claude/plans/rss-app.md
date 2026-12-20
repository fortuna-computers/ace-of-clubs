# Plan: the RSS reader window `rss` (17.14b-c)

Goal: the GUI program `/sys/wm/rss` (Start menu `[Internet]` > "RSS Reader") that lists the
user's feeds, fetches and parses them with `sdk/rss` (17.14a) on a worker thread, lists their
items and shows one in a `ui_view`. Decisions: modules/apps/rss.md "RSS reader (17.14)"; this
plan adds only what the code needs.

Read first: `doc/developer/rss.md` (17.14a), `doc/developer/gui/ui-view.md`,
`.claude/modules/apps/gopher.md` Code map (gopherwin is the model: window, worker, pipe,
bookmarks glue), `programs/wm/gopherwin/gopher_job.[ch]` and its host test
`programs/wm/gopherwin/test/test_gopher_job.c` (loopback server thread),
`sdk/http/http_client.h` (`http_run`, `cancel_fd`), `sdk/util/bookmarks.h`, `sdk/ui/ui_bookmarks.h`.

## 17.14b Window, feed list, worker, items, view. Effort M.

1. **`programs/wm/rss/rss_job.[ch]`** (copied in shape from `gopher_job`: one thread per fetch,
   16 KB stack, joinable, a message pipe to the UI, a cancel pipe as `http_run`'s
   `cancel_fd`; no UI calls):
   ```c
   typedef enum { RJ_PROGRESS, RJ_DONE, RJ_FAILED, RJ_CANCELLED } rj_kind;
   typedef struct { rj_kind kind; size_t total; } rj_msg;      // bytes received so far
   typedef struct rss_job rss_job;
   rss_job *rss_job_start(const char *url, int *msg_fd);       // NULL and errno
   void rss_job_cancel(rss_job *j);
   // After the last message: joins the thread, frees the job. RJ_DONE: *doc is the parsed
   // feed (the caller frees it with rss_free); otherwise *doc NULL and err holds the reason
   // ("HTTP 404", "not a feed (root <html>)", http_run's message, "cancelled").
   void rss_job_finish(rss_job *j, rss_doc **doc, char *err, size_t err_size);
   ```
   `http_run` with `max_redirects = 5`; `on_headers` refuses a non-2xx status (err
   `HTTP <status>`); `on_body` passes each chunk to `rss_feed`; `RJ_PROGRESS` at most every
   16 KB. No `Accept-Encoding` (no gzip in `sdk/http` until 17.5b).
2. **`programs/wm/rss/rss_page.[ch]`** (pure): `char *rss_page_html(const rss_doc *d, int i,
   size_t *len)`: the HTML given to `ui_view_set_html`: `<h1>` title (a link to the item's
   link when there is one), a line with the date (local time, `%Y-%m-%d %H:%M`; the raw text
   when `date` is 0) and the author, a `<hr>`, then the item's `html`; a "(cut: the item was
   longer than 64 KB)" note when `truncated`. Text escaped. malloc'd; NULL on ENOMEM.
3. **`programs/wm/rss/rss.c`**: the window (about 700x440, resizable), a menu bar (Feeds: Add
   Feed..., Organize Feeds..., Refresh F5, Stop Esc, Quit; Item: Open in Browser Enter, Copy
   Link), and three panes from two `ui_split`s: left the feeds list (`ui_list`, title from the
   bookmark, or its URL), right top the items list (`ui_list_set_columns`: Date, Title), right
   bottom the `ui_view`; a status line under them.
   - The feed list: `bm_load` of `$HOME/.rss-feeds` (no `HOME`: a stderr line and an empty
     list, Add disabled, as `gopher_marks.c:23-27`). Add Feed asks for a URL in an input box,
     fetches it, and adds it with the feed's title on success (an error shows in a message box
     and nothing is added; a URL already in the list just selects it). Organize runs
     `ui_bookmarks_run` and reloads the list.
   - Per feed in memory: `rss_doc *doc` (NULL: not loaded), the last error, fetching or not.
     Selecting a feed shows its items if loaded, else fetches it (one job at a time: a second
     request waits for the running one to end, the latest wins). F5 fetches the selected feed
     again and replaces its doc. Stop cancels.
   - At start the first feed is selected (and so fetched).
   - Selecting an item shows `rss_page_html` in the view (scroll to top). `UI_LINK` and Open in
     Browser: absolute `http(s)` URLs only (a relative link resolves against the item's link
     with `url.h`); spawn `/sys/wm/web URL` in its own process group when `access(X_OK)` says
     it exists, else the status line "No web browser installed (/sys/wm/web)". Copy Link:
     `ui_clip_set_text`. Children are reaped (as gopherwin's telnet).
   - `UI_IMAGE` (until 17.14e): `ui_view_image_failed` at once.
   - Status line: "Fetching <title>... 34 KB", then "<n> items, 34 KB, 1.4 s" or the error
     (plus "parse stopped: <error>" when `doc->error` is set, "charset X not converted" when
     `!charset_known`, "only the first 200 items" when `items_dropped`).
   - stderr log lines (the board test reads them): `rss: GET <url>: <n> items, <bytes> bytes,
     <ms> ms` and `rss: <url>: <err>`.
   - Usage: `rss` takes no arguments (`usage: rss`, exit 2); no WM: exit 1 as gopherwin.
4. **Build:** `rom.cmake`: `program_sources_rss ${ACE_UI_VIEW} ${ACE_UI_BM} ${ACE_RSS}
   ${ACE_HTTP}` (remove duplicates), stack 32 KB to start (measure the peak with the stack
   watermark, write it in the comment and the Code map). Start menu: `RSS Reader =
   /sys/wm/rss` under `[Internet]` (`programs/etc/start.menu`).
5. **Docs:** `doc/user/apps/gui/rss.md` (window, menus, keys, files, what it doesn't do yet),
   linked from `doc/README.md` and the GUI apps index. Code map in `modules/apps/rss.md`.

**Tests (17.14b).**
- Host `test_rss_page` (`programs/wm/rss/test/test_rss_page.c`): title with and without link,
  escaping (`<` and `&` in title and author), date 0 shows the raw text, truncated note, the
  output through `ui_view`'s HTML builder without error (as `test_gopher_md` runs its output
  through `view_markdown.c`).
- Host `test_rss_job`: a loopback server thread answers a fixture feed (200, chunked and
  plain), a 404, a redirect to the feed, an HTML page (err "not a feed"), and a stall
  cancelled (RJ_CANCELLED within 1 s).
- Board `test/board/rss.t` (`% needs card`, modelled on `gopherwin.t`): usage (exit 2), no WM
  (exit 1); `HOME` set to a test folder whose `.rss-feeds` has one feed at
  `http://127.0.0.1:5301/feed.xml`; `nc -l 5301` serving an HTTP response with a 3-item feed;
  the log line says `3 items`; the request line was `GET /feed.xml`; a refused port leaves the
  window up with an error log line; nothing refused by the WM. The look, the panes and the
  links are by hand (COVERAGE "RSS reader").

## 17.14c Read state, default feeds, Refresh All, unread counts. Effort S.

1. **`programs/wm/rss/rss_read.[ch]`** (pure but for load/save):
   ```c
   typedef struct rss_read rss_read;   // opaque
   rss_read *rss_read_new(void);
   void rss_read_free(rss_read *r);
   int rss_read_load(rss_read *r, const char *path);   // missing file: empty, 0
   int rss_read_save(rss_read *r, const char *path);   // PATH.tmp then rename (as bm_save)
   bool rss_read_is(const rss_read *r, const char *feed_url, const char *key);
   int rss_read_set(rss_read *r, const char *feed_url, const char *key, bool read);
   #define RSS_READ_PER_FEED 500
   ```
   File lines `FFFFFFFFFFFFFFFF IIIIIIIIIIIIIIII` (FNV-1a 64 of the feed URL and of the item key,
   hex), oldest first; a set past 500 for a feed drops that feed's oldest. Bad lines are
   dropped on load. An item with an empty key is never stored (always unread).
2. **In `rss.c`:** an unread item has a dot icon in the items list (`ui_list_set_icon`, a
   small FVB built in memory as `gopher_icons.c` does; `ui_list` has no per-row bold, and a
   new widget call is out of this task); the feeds list shows "Title (5)" when 5 are unread.
   Selecting an item marks it read; Item menu: Mark Unread, Mark All Read (the feed). The file
   is saved when the selected feed changes, after Refresh All, and at exit (not on every
   click: the SD card).
3. **Default feeds:** ROM file `programs/etc/rss/feeds` (bookmarks format) installed as
   `/sys/etc/rss/feeds` (`rom_subdirs` gets `etc/rss`, `kernel/main/rom.cmake:283`). At
   start, a missing `$HOME/.rss-feeds` is copied from it. Candidates; check each from the PC
   first (`curl -sL -o f -w '%{http_code} %{size_download}'`: 200, a feed, under 300 KB,
   UTF-8 or Latin-1) and drop a failing one (say which in the commit message):
   LWN.net `https://lwn.net/headlines/rss`, Hacker News `https://hnrss.org/frontpage`,
   BBC News `https://feeds.bbci.co.uk/news/rss.xml`, G1 `https://g1.globo.com/rss/g1/`.
4. **Refresh All** (Feeds menu, Shift+F5): fetches every feed in list order, one at a time, the
   status line "Refreshing 2/4: <title>"; Stop ends the run; a failed feed keeps its old doc
   and its error shows when it is selected.
5. **Docs:** the user page gets read state, defaults, Refresh All.

**Tests (17.14c).** Host `test_rss_read`: set/is, unset, two feeds with the same key are
separate, the 501st drops the oldest of that feed only, save/load round trip, bad lines
dropped, missing file empty, empty key never stored. Board `rss.t`: the default feeds file is
copied into an empty `HOME` (compare with `/sys/etc/rss/feeds`), and after selecting the item
the window has, at exit, `.rss-read` with one line (drive the selection by keyboard if the
WM's test path allows it, as `gopherwin.t` does; else make it a hand check).

## Open

- Concurrent fetching (two feeds at once) and gzip would speed Refresh All; both wait for
  17.5a-b's pool and gzip.

Note (17.15g1): `UI_LINK`'s argument is a `const ui_view_link *` (`->target` is the string, plus `mods` and `button`), not a `const char *`.
