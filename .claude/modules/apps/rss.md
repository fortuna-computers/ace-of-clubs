# RSS reader (`sdk/rss/`, `sdk/yxml/`, `/sys/wm/rss`, task 17.14)

The feed library `sdk/rss/` (RSS, Atom and OPML on the vendored XML parser yxml) and the GUI
reader `rss` (`programs/wm/rss/`). Behavior: `doc/developer/lib-rss.md` (the library) and
`doc/user/apps/gui/rss.md` (the program). Plans: `rss-lib.md` (17.14a), `rss-app.md`
(17.14b-c), `rss-more.md` (17.14d-e; deleted).

## Code map

(Written by 17.14a and extended by each 17.14 subtask.)

- `sdk/yxml/` (yxml 6650790, unchanged; `README.ace`) and `sdk/rss/` (the library, recipe `ACE_RSS` in `sdk/ace.mk` and `sdk/ace-program.cmake`; API in `doc/developer/lib-rss.md`): `rss.h` (public), `rss.c` (the parser: a stack of levels says what each open element means, text goes into string builders, an item's builders are copied into one arena when it closes; charset sniff of the prolog and Latin-1/CP1252 conversion before yxml; Atom `type` and writing markup back; `rss_end` turns arena offsets into pointers), `rss_opml.c` (17.14d: `rss_opml_parse`/`rss_opml_write`, own yxml setup), `rss_date.c` + `rss_internal.h` (RFC 822 / 3339 to UTC, days-from-civil), `yxml_ace.c` (includes `yxml.c` with unused-parameter warnings off). Host test `sdk/rss/test/test_rss.c` (325 checks; each document whole, in 1-byte and 7-byte chunks) with fixtures in `sdk/rss/test/feeds/`.
- `programs/wm/rss/` (the reader, `/sys/wm/rss`; 17.14b): `rss.c` (window: two `ui_split`s with the feed list, the item list with Date and Title columns and the `ui_view`; per-feed state `feed_t` (url, doc, error) rebuilt by `reload_feeds` after Add and Organize by URL; `start_job`/`on_msg`/`end_job`/`drop_job` as gopherwin's; Add Feed fetches first (`adding`) and `add_done` saves it; `open_link` resolves with `url.h` and spawns `/sys/wm/web`; `UI_IMAGE` answers `ui_view_image_failed` until 17.14e), `rss_job.[ch]` (one fetch on a 16 KB thread: `http_run` with 5 redirects, a non-2xx status refused as `HTTP <n>`, each body chunk into `rss_feed`, message pipe and cancel pipe), `rss_page.[ch]` (pure: the item's HTML for `ui_view_set_html`). Host tests `test/test_rss_page.c` (through `ui__view_parse_html`), `test/test_rss_job.c` (loopback server: plain, chunked, 404, redirect, HTML page, refused, progress, cancel). Board test `test/board/rss.t`. `rom.cmake`: `program_sources_rss = ACE_UI_BM_ONLY ACE_HTTP_ONLY ACE_RSS`, uses `uiview z`, stack 32 KB (peak not measured). Start menu `[Internet]` > RSS Reader.
- 17.14c: `rss_read.[ch]` (read state: FNV-1a 64 hashes of feed URL and item key, oldest first, 500 a feed, `$HOME/.rss-read`; host test `test/test_rss_read.c`), in `rss.c`: `app.read`, unread dots (two 8x8 FVB icons uploaded by `upload_icons`, again on `UI_LOST`), `feed_row` ("Title (n)"), `mark_item`, `refresh_all_from` (`app.all` is the feed being fetched, -1 no run; `on_msg` goes on to the next), defaults through `bm_load_or_default` + `bm_save` from `/sys/etc/rss/feeds` (`programs/etc/rss/feeds`, `etc/rss` in `rom_subdirs`).
- 17.14e: `rss_images.[ch]` (pure: `rss_images_request` resolves the `src` against the item's link and answers hit/queued/fail, 40 requests a page; `_next`/`_done(converting)` run one at a time, `_converted` (from `UI_IMAGE_DONE`, 18.16.7c) stores the FVB; cache by URL and box, 512 KB LRU), `rss_job_start_raw`/`rss_job_finish_raw` in `rss_job.c` (body into memory up to a cap, `Content-Type` via `on_line`), `rss_page.c` adds `<img>` of the item's `image` when the HTML has none; in `rss.c`: `on_image`, `images_pump`/`on_imsg` (`ui_view_set_image_data`: the view converts on its worker)/`on_image_done`/`images_drop`/`end_ijob`, `start_job` drops pictures (feeds first), Item > Load Images (`app.load_images`). `ACE_IMAGE` comes with `uiview`: no build change. Host tests `test/test_rss_images.c`, raw cases in `test_rss_job.c`.

## Decisions

- **2026-12-19, RSS reader (17.14).** Andre's choices:
  - **XML parser: yxml**, vendored in `sdk/yxml/` (one C file, MIT license): it streams byte by
    byte and does no allocation, so a feed is parsed straight from `http_run`'s body chunks in
    a few KB. Not our own tokenizer (one more parser to keep up) and not expat (about 10 times
    the size). yxml does not resolve namespaces: names come as written, so the library matches
    the conventional prefixes (`content:`, `dc:`, `atom:`, `media:`, Atom's default namespace).
    A feed that binds them to other prefixes loses those fields (rare in real feeds).
  - **Library `sdk/rss/` (recipe `ACE_RSS`), parsing only:** `rss_new`, `rss_feed(p, buf, n)` per
    chunk, `rss_end` returns an `rss_doc` (feed fields and an `rss_item` array, strings in
    UTF-8, dates as `time_t`), `rss_free`. Fetching stays in `sdk/http`. Why: host-testable
    with files, and reusable by a later CLI or Lua binding. OPML import and export are in it
    too (17.14d, same parser).
  - **Formats:** RSS 0.91/0.92/2.0, RSS 1.0 (RDF), Atom 1.0. The body: `content:encoded` or Atom
    `content` over `description`/`summary`; RSS descriptions are HTML; Atom `type="text"` is
    escaped into HTML, `xhtml` written back out as markup. Caps: 200 items a feed, 64 KB of
    text an item (cut at a UTF-8 boundary, flagged). Dates: RFC 822 and RFC 3339, raw text
    kept when they don't parse; items keep the feed's order. Charset: UTF-8; ISO-8859-1 and
    Windows-1252 from the XML prolog converted; others passed through and flagged.
  - **Program `rss`** in `[Internet]` ("RSS Reader"): three panes (feeds with unread counts,
    items with Date and Title, unread marked by a dot icon (`ui_list` has no per-row bold), the item in a `ui_view`). Feed list
    `$HOME/.rss-feeds` in the bookmarks format (`bm_list`, Organize through
    `ui_bookmarks_run`), seeded from the ROM file `/sys/etc/rss/feeds` when missing. A worker
    thread (as gopherwin's) fetches one feed at a time with Stop; a feed is fetched when first
    selected, F5 refreshes, Refresh All goes one by one. Parsed feeds stay in memory for the
    session; no disk cache, no offline reading.
  - **Read state** in `$HOME/.rss-read`: one line per read item (feed hash, item hash; the item
    key is guid, else link, else title), at most 500 per feed, oldest dropped. Mark Read on
    selection, Mark Unread, Mark All Read.
  - **Links** open in `/sys/wm/web URL` when that file exists, else the status line says no
    browser is installed; Copy Link always works.
  - **Images inline (17.14e):** the item's own pictures load into the view where they are
    (`UI_IMAGE`), fetched by the program's worker one at a time, with the web browser's
    limits (40 an item, 1 MB a file, a 512 KB converted cache by URL). A feed's
    `media:thumbnail`/`media:content`/image `enclosure` shows above the body when the HTML
    has no picture. Not needing 17.5: the RSS reader has its own small fetch queue.
  - **OPML (17.14d):** Feeds > Import OPML (adds the feeds not already in the list, by URL;
    folders flattened) and Export OPML (OPML 2.0).
  - **Not in 17.14:** feed autodiscovery from an HTML page, automatic refresh, a CLI, a Lua
    binding.

- 17.14d: Feeds > Import OPML... / Export OPML... in `rss.c` (`import_opml`, `export_opml`; `in_marks` because `app.feeds` is only rebuilt by `reload_feeds` after the import loop); `program_sources_rss` adds `ACE_UTIL_FILE` for `file_read_all`.
- **2026-12-20, Today feed and dates (18.13).** (Andre, planning interview.) A "Today" entry at the top
  of the feed list shows the loaded articles of every feed dated today in local time
  (`clock.utc_offset`), newest first; Refresh on it refreshes every feed. Date column: `14:05` for
  today, `Dec 19 14:05` otherwise, wide enough for it.
- **2026-12-21, rss, news, gopherwin and gemini convert pictures on the view's worker (18.16.7c).** (Andre.) `rss_images` splits "done" (the download ended; the request moves to a converting list) from "converted" (stores the FVB, called from `UI_IMAGE_DONE`), so the next download no longer waits for a conversion. `rss_images_done` takes a `converting` bool: a download that failed before conversion leaves no entry waiting for an event that never comes. `gopherwin` and `gemini` keep `img_info` on the UI thread (the source size) and show their status line from the event. Why: the UI thread stays free while pictures decode (18.16.6).
- **2026-12-21, Today row removed (18.13.3).** (Andre.) The Today row of the feed list (entry "Today feed and dates (18.13)") goes, with `rss_today_items` and its state; feed i is row i again. The date column format of that entry stays. Plan: `rss-no-today.md`.
