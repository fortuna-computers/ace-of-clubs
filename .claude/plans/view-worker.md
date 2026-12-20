# Plan: pages laid out on a worker thread (18.16.5a, 18.16.5b, 18.16.5c)

Decision: modules/apps/document.md "Pages laid out on a worker thread (18.16.5)"; this plan
adds only what the code needs. Three tasks, each its own commit, in order; delete this file
with the last (18.16.5c). Code map of the view: `modules/apps/document.md` "Code map"
(add the new file there in 18.16.5a).

## Facts (checked)

- Showing a page is two pure steps then one widget step: `ui__view_parse_html` /
  `ui__view_parse_markdown` (`view_internal.h:121,126`) build a `ui_view_model`;
  `lay_out` (`ui_view.c:184`) calls `ui__view_layout` (`view_internal.h:206`) once or twice
  (without, then with the scroll bar) with the width, the font cell (`ui__font_cell`, read
  on the main thread before) and `has_glyph` (`ui_view.c:174`, pure: a code point and a
  font slot); `install` (`ui_view.c:1276`) swaps doc and layout into the widget, frees the
  old ones, resets pictures and forms, scrolls to the top and asks for images.
- Synchronous relayouts today: `relayout_at` (`ui_view.c:253`) from `ui_view_set_image`
  (`:1086`), `ui_view_image_failed`'s neighbours and `lost` (`:1118`), `UI_MSG_RESIZE`
  (`:1152`), the size query and `paint` when the font changed (`:513`, `:1145`).
- `ui.h:21`: the library is not thread-safe. Programs already run threads
  (`mail_net.c:765` `thrd_create`); malloc is safe across a process's threads.
- `ui_watch_fd(fd, events, cb, user)` (`ui.h:83`) runs a callback from the main loop.
- Callers that read the page right after setting it: wiki (`wiki.c:243-247` headings,
  `:366`, scroll to anchor `:401,407`), web (`web.c:193`, title `:240`, anchor `:224`,
  `layout_ms` `:71`), mail (`mail.c:436`).
- Thresholds: `WM_HUNG_MS 2000` (`programs/wm/wm/wm.h:39`). Queue run 2026-12-20
  (`.claude/QUEUE_REPORT.md` "18.11.1"): Brazil (1177 KB) json 0.6 s, clean 0.2 s,
  layout 0.7 s on the board.

## 18.16.5a The worker and `ui_view_load_*` (sdk/ui). Effort M.

1. Measure first: `uitest loadbench` (`programs/tests/uitest/uitest.c:1392` has the mode
   switch) builds synthetic HTML of 100, 200, 500 and 1000 KB (paragraphs, headings, a
   table, links) and prints `loadbench N KB parse N ms layout N ms` for each. Run on the
   board. If 1000 KB takes under 1 s in all, stop: commit only the bench, and report to
   Andre (the hang's cause is elsewhere).
2. `sdk/ui/view/view_worker.[ch]` (internal, `ui__view_worker_*`): one thread per process,
   started at the first job and kept until exit (32 KB stack; measure parse and layout
   depth with the bench's biggest page and adjust; note the figure in the file's comment).
   A FIFO of jobs, a mutex and a condition variable; one pipe, its read end watched with
   `ui_watch_fd`; the worker writes one byte per finished job. A job holds: the view's id
   (not the widget pointer), a generation, the input (copied by the caller), the width(s),
   font cell and slot, the image sizes (copied, for 18.16.5b), and the result (model,
   layout, bar flag, errno).
3. In `ui_view.c`: `ui_view_load_html(w, html, len, charset)` and
   `ui_view_load_markdown(w, md, len)`: validate as `set_*` does (EINVAL, NULL), copy the
   input, bump the view's generation, submit; 0, or -1 and errno (ENOMEM; EAGAIN when the
   thread can't start). A pending job of the same view is dropped from the queue; a running
   one finishes and its result is freed. The pipe callback: find the view by id (gone:
   free the result), check the generation (old: free), `install` the result (the same
   function `set_*` use; split `install` so it takes a ready layout), then send `UI_LOADED`
   to the widget's callback with `int *err` (0 or the errno; on an error the old page stays).
   Destroying a view marks its id dead; results for it are freed on arrival.
4. `set_*` keep their code path (parse + lay out + install on the caller's thread).
5. `ui.h`: `UI_LOADED` in the event enum (comment: "view (ui_view.h): a page asked with
   ui_view_load_* is shown (arg: int *: 0 or errno)"); `ui_view.h`: the two functions with
   their comment (when to use them instead of `set_*`; title, headings and anchors are the
   new page's only after `UI_LOADED`).
6. Tests (host, `sdk/ui/test/test_ui_view.c`, real thread; the main loop step that runs
   watched fds must be drivable from the test: check how other tests use `ui_watch_fd`):
   a load gives one `UI_LOADED` with 0 and the title and headings of the new page; two
   loads in a row: one `UI_LOADED`, the second page shown; a load then destroying the view:
   no event, no leak (the leak checker of `make test`); bad HTML input that fails to parse
   (ENOMEM through `ui__view_realloc` failing) gives `UI_LOADED` with ENOMEM and the old
   page stays; `set_markdown` after a pending load: the load's result is dropped (the
   generation). Board: `ui.t` one case with `uitest` loading a page and printing the event.
7. Docs: `doc/developer/gui/ui-view.md` (the two functions, `UI_LOADED`, when to use
   them), `doc/developer/gui/ui.md` if it lists events; Code map in
   `modules/apps/document.md` gains `view_worker.[ch]`.

## 18.16.5b Relayouts on the worker (sdk/ui). Effort M. Needs 18.16.5a.

1. `relayout_at` submits a relayout job (the current doc is read by the worker: it must
   not change while the job runs; the doc only changes in `install`, which bumps the
   generation, so a stale relayout is freed on arrival). Per view: at most one relayout
   running and one waiting; a new request replaces the waiting one (40 images arriving ->
   a few relayouts).
2. Until it arrives the old layout stays drawn; pictures that arrived are kept in `isz`
   and drawn by the next layout. On arrival: swap the layout in and keep the scroll by text
   offset as `relayout_at(keep_offset)` does today; the selection (offsets) stays valid
   because the doc did not change; then `request_images` (`ui_view.c:1087`).
3. Font change in `paint` and the size query: submit and paint the old layout this time.
   Resize: submit; paint the old layout clipped to the new size meanwhile.
4. No event to the program for a relayout.
5. Tests (host): 10 `ui_view_set_image` calls in a row run at most 2 layouts (count them
   through a test hook or the layout's call count); resize while a relayout runs ends with
   the layout for the last size; scroll position by offset kept across an image relayout.
   Board: `ui.t`/`web.t` still pass.
6. Docs: `doc/developer/gui/ui-view.md` (images and resize lay out in the background: the
   page may show the old layout for a moment); internals Code map note.

## 18.16.5c mail, wiki and web use `ui_view_load_html` (programs). Effort S. Needs 18.16.5a.

1. mail (`mail.c:436` in `show_body`): `load_html`; the code after the set (status,
   attachments line) moves to the `UI_LOADED` handler if it reads the page. Stderr line
   `mail: view N KB html in N ms` (from the load call to `UI_LOADED`).
2. wiki (`wiki.c:366`): `load_html`; the contents pane (`:243-247`) and the scroll to the
   anchor (`:401,407`) move to `UI_LOADED`. Its own json parse and clean stay on the main
   thread (0.8 s on Brazil); note it in the commit as the next suspect if 18.11.1 still
   happens.
3. web (`web.c:193`): `load_html`; the title (`:240`) and anchor (`:224`) move to
   `UI_LOADED`; `layout_ms` measures load to `UI_LOADED`.
4. Tests: board `mail.t`, `wiki.t`, `web.t` pass. COVERAGE hand checks: a big newsletter in
   mail opens and the window keeps answering; wiki "Brazil" and "World War II" open with the
   window responsive (move it during the load); web en.m.wikipedia.org/wiki/Brazil.
5. Docs: none (no user-visible behavior beyond not hanging), unless the program pages
   mention load times.
6. In `TASKS.md` note on 18.11.1 and 18.16.5 that they are checked by hand after this.
