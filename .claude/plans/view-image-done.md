# Plan 18.16.7: the other picture programs convert on the view's worker (`UI_IMAGE_DONE`)

## Goal
wiki, web, rss, news, gopherwin and gemini still run `img_convert` on the UI thread (0.5-0.6 s per
300x200 JPEG on the board, measured in 18.16.6), so their windows freeze while pictures arrive.
Switch them to `ui_view_set_image_data` (18.16.6). Four of them cache the **converted** picture
(FVB) and web counts shown/failed pictures, but `ui_view_set_image_data` never gives the program
the FVB or the outcome. So the view first gets a new event, `UI_IMAGE_DONE`, that hands both back.

Three subtasks, each one tested commit:
- **18.16.7a** (SDK): the event. S.
- **18.16.7b** (wiki, web): the two with the most pictures, caches and (web) counts. M.
- **18.16.7c** (rss, news, gopherwin, gemini). S.

## Decisions
document.md "Picture results back to the program (18.16.7)". What the code needs:
- `sdk/ui/ui.h`: `UI_IMAGE_DONE` appended **after** `UI_LOADED` (end of the event enum; never
  reorder), comment: `// document view (ui_view.h): a picture given with ui_view_set_image_data is shown or failed (arg: const ui_view_image_done *)`.
- `sdk/ui/ui_view.h`, next to `ui_view_set_image_data`:
  ```c
  // UI_IMAGE_DONE's argument, valid during the callback only.
  typedef struct {
      int index;          // the UI_IMAGE request answered with ui_view_set_image_data
      const void *fvb;    // the converted picture (n bytes) when shown (err 0); NULL otherwise
      size_t n;
      int w, h;           // its size in px (0 when not shown)
      int err;            // 0: shown; else why not (the img_convert errno, ENOSPC, ...)
  } ui_view_image_done;
  ```
- Sent once per `ui_view_set_image_data` call that returned 0, from `image_loaded`
  (`sdk/ui/view/ui_view.c:1504`), after the picture is set or failed. Not sent when the job is
  dropped (page changed, view gone: the early return at `:1508`). Not sent for
  `ui_view_set_image` / `ui_view_image_failed` (the caller knows the result already).
- `err` when `ui_view_set_image` fails after a good conversion: its errno (ENOSPC). `fvb` NULL.
- The view keeps its own stderr line for an undecodable picture (`:1516`). Programs no longer log
  decode failures; they still log download errors.
- `w`, `h`: from `img_convert`'s `*w, *h` (the worker job passes NULL today: add two fields to the
  job, `view_worker.h`).

## Facts (checked)
- `image_loaded` (`ui_view.c:1504-1524`) is the one place a worker picture lands; `widget_of_md(m)`
  gives the widget for `ui_emit(w, UI_IMAGE_DONE, &d)`. One callback per (widget, event)
  (`ui.h`, `ui_on`): `ui_view_images_from_files` sets only `UI_IMAGE` and `UI_DESTROYED`
  (`ui_view_files.c:154`), so no clash.
- Callers of `img_convert` on the UI thread: wiki `wiki.c:506` (`got_image`), web
  `web_img.c:224` (`show`), rss `rss.c:442` (`on_imsg`), news `news.c:551` (same shape as rss),
  gopherwin `gopherwin.c:778`, gemini `gemini.c:1019` (`on_image`).
- Caches: `wiki_imgcache` (by URL only, `wiki_imgcache.h:14-18`), `web_cache` (URL + box,
  `web_cache.h`), `rss_images` (URL + box, `rss_images.c:143` `store`, called by
  `rss_images_done(ri, fvb, n)`; news uses the same file). Cache hits stay on
  `ui_view_set_image` (instant, no conversion) everywhere.
- `img_fit` never enlarges (`sdk/image/image.h:47-48`): wiki's `img_info` clamp
  (`wiki.c:505-506`) is redundant.
- Host test pattern for worker pictures: `test_image_data` and `wait_count` in
  `sdk/ui/test/test_ui_view.c` (~`:1266`, `:1324`), fixtures read with `read_fix`.

## 18.16.7a: the event (SDK)
1. `view_worker.h/.c`: the image job gets `int w, h`, filled by `img_convert`.
2. `ui.h`: `UI_IMAGE_DONE`. `ui_view.h`: `ui_view_image_done` and a sentence on
   `ui_view_set_image_data` ("then sends UI_IMAGE_DONE").
3. `image_loaded`: build the struct (fvb/n/w/h only when the picture's state became set; else
   `err` = the job's err or the errno of `ui_view_set_image`) and `ui_emit` it after the state
   change. The emit is the last use of `m`/`j` data except `ui__view_job_free(j)` (the callback
   may destroy the view or load another page: copy what is needed before, free the job after).
4. Tests in `test_ui_view.c`: a good PNG/GIF gives one `UI_IMAGE_DONE` with `err 0`, the right
   index, a valid FVB (`n > 0`, `w`/`h` within the box); bad bytes give one with `fvb NULL`,
   `err != 0`; a page changed before arrival gives none; three pictures give three events, one
   per index; `ui_view_set_image` and `ui_view_image_failed` give none; a callback that sets a new
   page from inside `UI_IMAGE_DONE` does not crash (ASan if the host build has it).
5. Docs: `doc/developer/gui/ui-view.md` (the event in the events table near `:318`, the struct,
   a line in the `ui_view_set_image_data` section: use the event to cache the FVB or count
   results), `doc/developer/gui/ui.md:511` event list. Code map line in
   `.claude/modules/apps/document.md` (view_worker entry): "18.16.7a: `UI_IMAGE_DONE`".

## 18.16.7b: wiki and web
wiki (`programs/wm/wiki/wiki.c`):
1. `got_image`: for each `img_wait` entry of the job, `ui_view_set_image_data(app.view,
   q->index, r->body, r->len)` (each its own box; the view copies). Drop the `img_info` clamp. A
   download error or a -1 from the call: `ui_view_image_failed` + the existing stderr line.
   Count `img_done` per download as now.
2. Keep a list of indexes in conversion with their URL (reuse `img_wait` with a state, or a
   second small array of `IMG_PER_PAGE`): `UI_IMAGE_DONE` handler puts the first shown FVB per URL
   into `wiki_imgcache` (copy: `wiki_imgcache_put` takes ownership, so `malloc` + `memcpy`), then
   forgets the index. Page change already resets `img_wait` (`:425`): reset the new list there.
3. The `wiki: images ...` summary line: written when downloads are done, as now (conversion
   time is not counted; say so in the commit).

web (`programs/wm/web/web_img.c`):
4. `show`: `ui_view_set_image_data(m->view, it->index, res->body, res->body_len)`; on 0 move the
   item (index, url, box) to a `converting` array (`WEB_IMG_MAX`), else `answer_failed`.
5. `web_img_done(web_img *m, const ui_view_image_done *d)` (new, in `web_img.h`), called by
   web.c's `UI_IMAGE_DONE` handler: find the index, `err 0` -> `web_cache_put` + `ok++`, else
   `failed++` (no `ui_view_image_failed`: the view answered already); `done++`, `progress(m)`
   (the "Images: 7 of 9 shown" line), free the url. The counts now finish when the last
   conversion ends, not the last download.
6. `web_img`'s reset/free for a new page frees the `converting` entries.
7. Board: `BOARD_TEST_ARGS="wiki web" make board-test` (after `make flash`). Host:
   `test_web_cache.c` unchanged; the wiki/web host tests still pass.
8. Docs: `doc/` pages of wiki and web only if they mention when pictures appear (grep "picture"
   in `doc/user/apps/wiki.md`, `web.md`). Module files: `modules/apps/web.md` line 14
   (`img_convert on the UI thread` -> worker + `web_img_done`), `modules/apps/wiki.md` Code map.

## 18.16.7c: rss, news, gopherwin, gemini
rss and news (`rss.c` `on_imsg`, `news.c` same function), with `rss/rss_images.[ch]`:
1. `rss_images_done(ri, fvb, n)` splits in two: `rss_images_done(ri)` ends the running download
   (the queue moves on) and remembers the request (index, url, box) in a small "converting"
   list; `rss_images_converted(ri, index, fvb, n)` stores into the cache when `fvb != NULL` and
   forgets the index. `rss_images_reset` clears the list.
2. `on_imsg`: after the download, `ui_view_set_image_data(app.view, index, data, len)` (text/*
   still refused first), then `rss_images_done`, `images_pump` at once: the next download does not
   wait for the conversion.
3. A `UI_IMAGE_DONE` handler on the view: `rss_images_converted(app.imgs, d->index, d->fvb, d->n)`,
   `images_status()`. Same in news.
4. `test_rss_images.c`: a done then converted request is a hit next time; converted with
   `fvb NULL` stores nothing; reset forgets in-flight conversions; converted for an unknown index
   is ignored.

gopherwin and gemini (`on_image`):
5. `img_info` stays on the UI thread (header only) for the source size; then
   `ui_view_set_image_data(w, r->index, data, app.raw_len)`; on -1 `image_failed(w, index, errno)`.
   Remember `sw, sh` in `app`.
6. A `UI_IMAGE_DONE` handler: `err 0` -> the existing stderr and status lines with
   `sw x sh -> d->w x d->h`; else the status line "Can't show ...: reason" (no stderr line: the
   view wrote one). The `icon:` path stays `ui_view_set_image`.
7. Board: `BOARD_TEST_ARGS="rss news gopherwin geminiwin" make board-test`.
8. Docs: `modules/apps/rss.md:15` and `news.md:18` (convert on the worker, the split
   `rss_images` calls).

## Open
- Programs whose pictures fail late (decode on the worker) now learn it only through the event;
  a program that sets no `UI_IMAGE_DONE` handler still gets "[alt]" and the view's stderr line,
  which is enough for mail and `ui_view_images_from_files` (unchanged).
- The worker's 32 KB stack with big pictures: OPEN_QUESTIONS "The view worker's 32 KB stack with
  pictures (18.16.6)". web and wiki send more and bigger pictures than mail did: if a board run
  faults in the worker, raise `STACK_BYTES` and say so in the commit.
