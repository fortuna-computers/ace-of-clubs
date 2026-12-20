# Plan: hangs and errors in the network apps (18.11.1, 18.12.1, 18.14.1, 18.15.1)

Four bug tasks, each its own commit. Delete this file with the last. For each: reproduce on
the board first, find the cause, fix, add a test. If the cause is outside the app (kernel,
WM, `sdk/http`, TLS), stop and report to Andre before changing it.

## 18.15.1 News: "Can't start the request: Success" after adding the key

Facts:
- `start_job` (`programs/wm/news/news.c:339-356`) calls `news_job_start`, frees the URL,
  prints to stderr and then formats `strerror(errno)` for the status line: `fprintf` and `free`
  may change `errno` before it is read.
- `news_job_start` (`programs/wm/news/news_job.c:108-135`) sets `errno = e` on every failure:
  ENOMEM, `pipe`'s errno, or `pthread_create`'s return value. If `pthread_create` failed by
  returning -1 (not an error number), `e` is -1 and `strerror(-1)`... check how the kernel's
  `pthread_create` reports errors (`doc/developer/posix/pthread.md`).
Steps:
1. Save `errno` right after `news_job_start` fails and use the saved value in both messages.
2. Reproduce: add a key in the News window (fresh start and with a job running) and read the
   real error. Likely: the previous job's thread is not finished when the new one starts
   (thread or memory limit), since `drop_job` cancels without waiting. Fix by cause (wait for
   the old thread, or reuse it).
3. Test: host test of the start/stop sequence if the job code is testable with a stub; board:
   `news.t` sets a key and starts a request without the error line.

## 18.14.1 Weather: adding a place hangs the app

Facts: requests go through `http_fetcher` on its own thread (`programs/wm/weather/weather.c:286-288,
371,604`); the JSON parse and the list run on the main thread (`rom.cmake:48` comment); places
are `weather_places.c`. Stack 32 KB (`rom.cmake:48`).
Steps:
1. Reproduce (Add place..., type a city, pick it). Note where it hangs: run `ps` (18.6.1) or
   kshell `ps`, and a backtrace (kshell's backtrace command, if any: `doc/user/apps/shell/`
   kshell page) of the main thread.
2. Candidates: a blocking call on the main thread (a geocoding request made synchronously, a
   modal dialog waiting for a fetch whose answer is read only by the main loop: a deadlock),
   the stack (32 KB "measure" note: the geocoding JSON may be bigger), or a loop in the
   places list code when the list is full or the name repeats.
3. Fix by cause; host test for pure code (places list), board `weather.t` adds a place.

## 18.11.1 Wikipedia: opening an article hangs, then the app closes

First: 18.16.5c moves wiki's page layout to a worker thread (`.claude/plans/view-worker.md`); check by hand after it. If it still hangs, the steps below apply (json parse and clean stay on the main thread).

Facts: `programs/wm/wiki/`; fetches through `http_fetch_*` (`wiki.c:528-773`), cleanup in
`wiki_clean.c`, sections in `wiki_sections.c`; stack 32 KB "measure" (`rom.cmake:45`).
"Hangs then closes" matches the WM disconnecting a hung client (`WM_HUNG_MS 2000`,
`programs/wm/wm/wm.h:38-39`) after a long busy stretch on the main thread, or a crash.
Steps:
1. Reproduce with a long article (e.g. "Brazil") and a short one; capture stderr (run it from
   `term` with `2>/sd/wiki.log`) and the WM log; time the main thread's work (parse, clean, layout).
2. Candidates: the article's HTML/wikitext cleaned and laid out in one go on the main thread
   (seconds on big pages), stack overflow in a recursive cleaner, memory (`ENOMEM` on a big page).
3. Fix by cause: work in chunks or on a worker thread, a size cap with a message, or a
   bigger stack (measured). If the WM's hung-client rule is the closer, see 18.5.3.
4. Test: host test with a large saved article fixture through the cleaner (time and memory
   cap, `make test` runs under a cap: 16.57); board `wiki.t` opens one article.

## 18.12.1 Web browser: en.m.wikipedia pages show no images

Facts: `programs/wm/web/web_img.c` fetches the images the view asks for (`UI_IMAGE`
requests, `web_img.h`), up to `WEB_IMG_MAX` 40, files up to 1 MB, relative to the page URL.
Steps:
1. Save an en.m.wikipedia page's HTML (`fetch` to the SD card) and look at its images. Known
   mobile-Wikipedia patterns: images are lazy-loaded as `<span class="lazy-image-placeholder"
   data-src="//upload.wikimedia.org/..." data-width=...>` inside `<noscript><img ...></noscript>`;
   URLs are protocol-relative (`//host/path`); many are SVG rendered as PNG thumbnails
   (`.svg.png`), some WebP.
2. Check each against the code: does `ui_view_set_html` keep `<noscript>` content or the
   placeholder `span` (`doc/developer/gui/` ui_view page lists what is dropped); does URL
   resolution handle `//host/path` (`sdk/http` URL join or `web_util.c`); are PNG thumbnails
   decoded (`sdk/image`).
3. Fix in the right layer: the view (treat `<noscript>` content as shown when scripts are
   off, or map the lazy placeholder's `data-src` to an image) is `sdk/ui` and needs the
   ui_view docs updated; URL resolution in the browser.
4. Tests: host test of the HTML to image-request step with a trimmed saved page fixture
   (`sdk/ui/test/` or `programs/wm/web/test/`), and of `//` URL resolution. Hand check
   (COVERAGE): en.m.wikipedia.org/wiki/Brazil shows pictures.
