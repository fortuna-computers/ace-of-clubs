# Plan: OPML import/export and inline images in `rss` (17.14d-e)

Decisions: modules/apps/rss.md "RSS reader (17.14)"; this plan adds only what the code needs.
Both need 17.14b (and 17.14d's library half only 17.14a). Read first: `doc/developer/rss.md`,
`doc/user/apps/gui/rss.md`, the Code map in `modules/apps/rss.md`.

## 17.14d OPML import and export. Effort S.

1. **Library, `sdk/rss/rss_opml.c`** (in `ACE_RSS`; declarations in `rss.h`):
   ```c
   typedef struct { char *url; char *title; } rss_outline;
   // Every <outline> with an xmlUrl, at any depth (folders flattened), in document order;
   // title = the title attribute, else text, else "". *out malloc'd (free with
   // rss_opml_free). 0, or -1 and errno: EBADMSG (not OPML: root is not <opml>, or an XML
   // error; err says which and the line), ENOMEM. Duplicate URLs are kept (the caller merges).
   int rss_opml_parse(const char *text, size_t len, rss_outline **out, int *n,
                      char *err, size_t err_size);
   void rss_opml_free(rss_outline *o, int n);
   // OPML 2.0: <head><title>title</title></head>, one <outline type="rss" text= title=
   // xmlUrl=> per entry, attributes escaped (& < > " and newlines). malloc'd, *len set; NULL ENOMEM.
   char *rss_opml_write(const rss_outline *o, int n, const char *title, size_t *len);
   ```
   On yxml, sharing nothing with `rss.c` but the parser setup (a 512-byte stack).
2. **Program:** Feeds > Import OPML... (`ui_file_dialog_run`, open mode, `*.opml *.xml`):
   `file_read_all` (1 MB cap), parse, add every outline whose URL is not in the list yet
   (`bm_add`, title as is, or the URL when empty), up to `BM_MAX`; `bm_save`; a message box
   "Imported 12 feeds (3 already in the list)", or the parse error, or "the list is full
   (100 feeds): 4 not imported". Feeds > Export OPML... (save mode, default name
   `feeds.opml`): every feed, title "Ace of Clubs feeds"; written to PATH.tmp then renamed
   (as `bm_save`).
3. **Docs:** `doc/developer/rss.md` (OPML calls), `doc/user/apps/gui/rss.md` (the two menu
   items).

**Tests.** Host `test_rss` gets OPML cases: nested folders flattened in order, `title` over
`text`, an outline without `xmlUrl` (a folder) skipped, entities in attributes, not OPML
(an RSS file) -> EBADMSG, an XML error -> EBADMSG with the line; `rss_opml_write` then
`rss_opml_parse` round trip with `&`, `"`, `<` and UTF-8 in titles. The menu items are a hand
check (COVERAGE "RSS reader": import a real OPML from another reader, export, re-import:
nothing added).

## 17.14e Inline images. Effort M.

The item's pictures load into the view where they are, as `web` will (17.5d) but with the
reader's own small queue (no keep-alive pool needed).

1. **Lead image:** in `rss_page.c`, when the item's `html` holds no `<img` (case-insensitive)
   and `image` is set, put `<p><img src="IMAGE" alt=""></p>` between the `<hr>` and the body.
   Test it in `test_rss_page`.
2. **Fetch:** `rss_job` gets a second mode, `rss_job_start_raw(url, max_bytes, msg_fd)`:
   the body into memory up to `max_bytes` (past it: RJ_FAILED, err "over 1 MB"), handed over
   by `rss_job_finish_raw(j, &data, &len, &content_type, err, size)`. The feed job and the
   image jobs never run at once: one job at a time, feeds first (a feed fetch requested while
   images load cancels the image queue).
3. **`programs/wm/rss/rss_images.[ch]`**: the queue and the cache.
   - `UI_IMAGE`: resolve `src` against the item's link (`url.h`); `http`/`https` only (others
     `ui_view_image_failed`). A cache hit answers at once; else queue `{index, url, max_w,
     max_h}`. At most 40 requests per item (the rest fail). Selecting another item drops the
     queue (and cancels the running image job); answers for an old page are ignored by
     `ui_view` itself (`ui_view.h:126-129`).
   - On RJ_DONE: `img_convert(data, len, max_w, max_h, bg, ...)` on the UI thread (as
     gopherwin's `on_image`; bg = the view's background), `ui_view_set_image`, the FVB into
     the cache. Failure or a non-image content type: `ui_view_image_failed` and a stderr line
     `rss: image <url>: <err>`.
   - Cache: by URL plus box size, 512 KB of FVB in all, least recently used dropped first.
   - Status line "Images 3/12" while the queue runs.
   - Item menu (or View): Load Images, checked by default, kept for the session only; off:
     every `UI_IMAGE` fails at once.
4. **Build:** `program_sources_rss` adds `${ACE_IMAGE}`; measure the stack peak again (image
   decode runs on the UI thread) and update `rom.cmake`'s comment and the Code map.
5. **Docs:** `doc/user/apps/gui/rss.md` (images, Load Images, the limits).

**Tests.** Host `test_rss_job`: raw mode returns the bytes and the content type, the 1 MB cap
fails. Host `test_rss_images` (the queue logic with the job and the view faked: the queue
order, the 40 cap, the cache hit, LRU eviction past 512 KB, a non-http src fails, a page
change drops the queue). Board `rss.t`: the 3-item fixture's first item has `<img
src="http://127.0.0.1:5302/p.png">` served by a second `nc -l` with a small PNG from the test
folder: the log has no `rss: image` error line and the server got `GET /p.png`. The look is a
hand check (COVERAGE "RSS reader": a real feed with photos, e.g. BBC).
