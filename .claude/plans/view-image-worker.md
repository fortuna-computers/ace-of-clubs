# Plan 18.16.6: pictures converted off the UI thread (`ui_view_set_image_data`), mail first

## Goal
Mail stops answering while a message's pictures load. Each picture is fetched on a thread, but
`img_convert` (decode, scale, 16-color dither) runs on the UI thread. Measure first. If the
conversion is the cost, give `ui_view` a call that takes the raw bytes and converts them on the
view's worker thread, and switch mail to it.

## Decisions
document.md "Pictures converted on the view's worker (18.16.6)". What the code needs:
- `int ui_view_set_image_data(ui_widget *w, int index, const void *data, size_t n);` in
  `sdk/ui/ui_view.h`, next to `ui_view_set_image`. `data` is an encoded picture (any format
  `img_convert` reads), copied. The view converts it on its worker with the request's own
  `max_w` x `max_h` (kept per index by the view), `ui_color(UI_COLOR_FIELD)` read on the UI
  thread as the background, and `IMG_DITHER_FS`. Then it applies `ui_view_set_image` on the UI
  thread, or `ui_view_image_failed` with one stderr line naming the src and the reason. Returns
  0, or -1 and errno: EINVAL (bad or already answered index), ENOMEM, EAGAIN (no worker). Ignored
  (0) when the page changed since the request, as `ui_view_set_image`. Programs that use it link
  `ACE_UI_VIEW` (it carries the decoders already).
- Picture jobs are never dropped by a later job of the same view (pages and relayouts are). They
  are dropped only when the page they belong to is gone, using the same generation check.

## Facts (checked)
- `programs/wm/mail/mail.c:497` `give_image`: `img_convert` then `ui_view_set_image`, on the UI
  thread. Called from the part job (`:523`) and the web fetch (`:532`). `app.img_w/img_h`
  (`:73`, set in `on_image` `:547`) hold only the last request's box, so with several requests
  in flight a picture can be converted for another's box. The new call fixes that too.
- The worker: `sdk/ui/view/view_worker.[ch]`, one thread per process, jobs back through a pipe
  as `ui__view_loaded`. `ui__view_worker_submit` drops queued jobs of the same view
  (`view_worker.h`): picture jobs must be exempt.
- `sdk/ui/view/ui_view_files.c:89` (`ui_view_images_from_files`) also converts on the UI thread.
  Switch it too (same library, same gain for mdview and Help).
- Other callers of `img_convert` on the UI thread: wiki `:505`, web `web_img.c:224`, rss `:521`,
  news `:551`, gopherwin `:778`, gemini `:1019`. Not in this task: follow-up 18.16.7.

## Steps
1. Measure (stop point): in mail, log per picture `fetch ms`, `img_convert ms`, `set_image ms`
   and the bytes, on a message with ~10 web pictures (Andre has such mails; or a newsletter in
   the test account used by `mail.t`). Report the numbers to Andre in the session. If
   `img_convert` is not most of the time, stop: the plan is wrong, write what dominates into
   `TASK_NOTES.md` under 18.16.6 and stop before step 2.
2. `view_worker`: a job kind `IMAGE` (index, raw copy, max_w, max_h, bg, view id, gen). The
   worker runs `img_convert` (it is pure; check that `sdk/image` has no static state: grep
   `static` in `sdk/image/*.c`). On arrival (`ui__view_loaded`), drop the job if the view is
   gone or its gen changed, else call the existing `ui_view_set_image` path, or `image_failed`
   with an error line.
3. `ui_view.c`: keep each pending request's `max_w/max_h` (the model's image entry); add
   `ui_view_set_image_data`. Mark the index "answered" at submit, so a second answer gets
   EINVAL as now.
4. `ui_view_files.c`: use `ui_view_set_image_data` after reading the file.
5. mail: `give_image` calls `ui_view_set_image_data(app.view, index, data, n)`. Drop
   `app.img_w/img_h`. Keep the log lines.
6. Measure again with the same message: the window answers (menus open, scrolling works) while
   pictures arrive. Put the before/after numbers in the commit message.
7. Nothing for the other programs: 18.16.7 (already in `TASKS.md`) switches them.

## Tests
- Host, `sdk/ui/test/test_ui_view.c`: with the worker (check how the 18.16.5 tests drive it;
  the fake clock and `--wrap=poll`, DECISIONS "Fake clock in the UI host tests (16.3)"):
  a small PNG or GIF answered by `ui_view_set_image_data` arrives as a set image. Bad bytes
  give `image_failed` and a stderr line. A page changed before arrival drops it. A second
  answer for the same index gives EINVAL. Several pictures in a row all arrive, not dropped by
  each other or by a relayout. Destroying the view with a job queued leaks nothing (the host
  build's leak check, if any).
- Board: `BOARD_TEST_ARGS="mail mdview help" make board-test` (mdview and Help use
  `ui_view_images_from_files`).

## Docs
`doc/developer/gui/ui-view.md`: the new call, when to prefer it over `ui_view_set_image`.
`.claude/modules/apps/document.md` Code map: `view_worker` now converts pictures too.
