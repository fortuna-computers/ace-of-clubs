# Wikipedia (`/sys/wm/wiki`, `sdk/cjson/`, `sdk/http/http_fetch`, task 17.15)

The GUI program `wiki` (`programs/wm/wiki/`): Wikipedia through the MediaWiki API, the article
as cleaned HTML in `ui_view`. Also two SDK pieces it brings in: the vendored JSON parser cJSON
(`sdk/cjson/`, shared later by `news` 17.16 and `weather` 17.17) and the fetcher
`sdk/http/http_fetch.[ch]` (GETs into memory on threads, results through a pipe). Behavior:
`doc/user/apps/gui/wiki.md` (the program), `doc/developer/http.md` (`<http_fetch.h>`),
`doc/developer/json.md` (cJSON as the SDK ships it). (Plans all developed; deleted.)

## Code map

(Written by 17.15a and extended by each 17.15 subtask.)

- `sdk/cjson/cJSON.[ch]`, `LICENSE`, `README.ace`: cJSON 1.7.19, unchanged (17.15a). Recipe `ACE_CJSON`; header `<cJSON.h>` on the SDK's include path. A 1 MB string value parses with a peak of ~1.0 MB of `malloc` (the string is decoded straight into one block), so a 1 MB article is in memory twice (raw and parsed).
- `sdk/http/http_fetch.[ch]` (17.15b): `http_fetcher`: a `req` per URL (own cancel pipe, one thread), queue/running lists on the UI thread, a mutex-guarded done list and one byte per finished request on the message pipe; `http_fetch_next` joins the thread and starts the next. `clear` marks running requests `dropped` (freed when they finish) and frees finished ones at once; a stray byte finds no result and is skipped. Host test `sdk/http/test/test_http_fetch.c`.
- `sdk/cjson/test/test_cjson.c`: host test `test_cjson` (tree walk, escapes and surrogates, malformed input, no-NUL buffer, 1 MB string with the peak count).

- `programs/wm/wiki/wiki.c` (17.15c): the window: toolbar, `ui_split` (contents/suggestions `ui_list` | `ui_view`), one `wiki_tab` (language, history, article HTML), the `http_fetcher` (parallel 2: tags `TAG_ARTICLE`/`TAG_SUGGEST` with a sequence in the upper bits, stale answers dropped), `show_article` (timing line on stderr), `on_link` (via `wiki_classify_link`). `wiki_api.[ch]`: URL builders, `wiki_read_parse`/`wiki_read_suggest` (cJSON), `wiki_classify_link`; `wiki_hist.[ch]`: history with a cursor. Host tests `programs/wm/wiki/test/` (`test_wiki_api`, `test_wiki_hist`, fixtures in `data/` from the real API); board `test/board/wiki.t`.
- `programs/wm/wiki/wiki_clean.[ch]` (17.15d): tag scanner that drops whole elements by tag/class and the source-list sections (en/pt names), keeps the alt of math images, makes `//` URLs https; keeps what it cannot match. `wiki_cache.[ch]`: last 5 articles / 1 MB by (lang, title), newest always kept, owns the cleaned HTML (the tab no longer holds it). `wiki_options.[ch]`: Wiki > Options on `[wiki]` (lang, load, images). `wiki_api` gained `wiki_url_search/random`, `wiki_read_search` (builds the results page HTML), `wiki_read_random`. In `wiki.c`: `show_page` (articles and results pages; `wiki_entry.search` marks a results page in the history), `load` (cache first), `set_language`, tags `TAG_SEARCH`/`TAG_RANDOM`.
- `programs/wm/wiki/wiki_tabs.[ch]` (17.15g2): pure tab list (`wiki_tab`: language, history, kind, title, and the load state of its own fetch: `loading`, `seq`, `want`, `nav`, timing), cap 8, ids 1..255 never shared by live tabs, close picks the right neighbour else the left, `step` wraps. Test `test_wiki_tabs`. `wiki_cache_shrink` frees the oldest article. In `wiki.c`: `app.tab` is the shown tab; fetch tags are kind | tab id << 4 | seq << 12 (`MAKE_TAG`), suggestions use id 0; `show_page(t, ...)` only touches the view when `t` is shown; `show_tab`/`switch_to`/`close_tab`/`new_tab`/`open_in_new_tab`; `NAV_SHOW` shows a tab again without touching its history; `tstatus` keeps hidden tabs off the status line.
- `programs/wm/wiki/wiki_sections.[ch]` (17.15f): pure; the parts of an article loaded section by section (lead + level-2 sections with the API's `index`), the outline (every API section but the dropped ones, each with its owning part), `wiki_sections_html` (loaded parts as they are, a heading plus "Load section" link `#wiki-load-N` for the rest), `wiki_sections_link`, `wiki_sections_part_of`. Test `test_wiki_sections` (fixtures `outline.json`, `section.json`). `wiki_cached` gained `secs` (an entry then has no `html`; `wiki_cache_put_sections`, `wiki_cache_grown`, `wiki_cache_peek`, `wiki_cache_remove`); `wiki_api` gained `wiki_url_outline`, `wiki_url_section`, `wiki_read_outline`; `wiki_clean_drops_section`. In `wiki.c`: `TAG_OUTLINE`/`TAG_SECTION`, `got_outline`, `got_section` (the lead opens the article; later parts rebuild the page and restore the scroll), `sec_pump`/`sec_near` (one part at a time: the one asked for, else the first unloaded heading at or below the top and within two view heights; the heading's place is found by scrolling to it and back), `sec_tick` (250 ms timer), `go_anchor`, `tab_secs`. The tab's section state is in `wiki_tab` (`sec_*`).
- `programs/wm/wiki/wiki_imgcache.[ch]` (17.15e): pure; converted pictures (FVB) by URL, a byte cap (`WIKI_IMGCACHE_BYTES`, 512 KB), oldest out first. Test `test_wiki_imgcache`. `wiki_clean` gained `put_img`/`pick_srcset` (widest srcset candidate within `WIKI_IMG_MAX_W`, srcset dropped). In `wiki.c`: second `http_fetcher` `app.imgs` (parallel 2, 1 MB cap, same pool), `on_image` (cache, or queue in `app.img_wait`, one download per URL), `got_image` (`ui_view_set_image_data` per box; `on_image_done` caches the first converted FVB per URL from `UI_IMAGE_DONE`, 18.16.7b), `images_new_page`, `toggle_images` (View > Images).

## Decisions

- **2026-12-19, Wikipedia program (17.15).** Andre's choices in the planning interview:
  - **JSON, not XML**, from the MediaWiki API (`format=json&formatversion=2`), even though
    the API offers XML and yxml comes with 17.14: 17.16 and 17.17 need JSON anyway, so the
    dependency comes in once, here.
  - **cJSON** (one C file, MIT), vendored in `sdk/cjson/` (recipe `ACE_CJSON`), over jsmn:
    it unescapes strings (with `\u` surrogates) and builds a tree, so the three programs
    don't each walk tokens and decode escapes. Cost accepted: a 1 MB article is briefly in
    memory twice (raw and decoded), in a PSRAM heap.
  - **A shared fetcher in `sdk/http`** (`http_fetch.h`), not a copy of gopherwin's job:
    `wiki`, `news` and `weather` all GET JSON then images with Stop. Up to N GETs at a time
    into memory, results through one pipe the UI watches (`ui_watch_fd`); no progress
    messages, no files (those stay `web`'s own needs). `web` and `rss` keep their own
    job code; moving them onto it is a later task, with Andre's OK.
  - **Two load modes**, chosen in Wiki > Options (`[wiki] load`): `whole` (default): one
    `action=parse` call, the HTML cleaned before `ui_view` sees it (edit links, references,
    navboxes, maintenance boxes, the References/External links sections), a timing line on
    stderr to measure big articles; `sections`: the lead and an outline first, each level-2
    section fetched on demand (`section=N`), the whole HTML set again each time with the
    scroll restored, so `ui_view` needs no "append" call.
  - **Languages:** English and Portuguese. View > English / Portuguese (and a toolbar button)
    swaps the current tab's article for the same article in the other language (its
    langlinks; greyed out without one); new tabs take the language chosen last; `[wiki] lang`
    (default `en`) is only the language at start. Other languages, bookmarks and an offline
    cache are not in v1.
  - **Tabs** (Andre added them to v1): Ctrl+T, Ctrl+W, Ctrl+Tab, at most 8, titled by the
    article. One `ui_view` for all tabs (each view may take 192 KB of card memory for
    images, so 8 live views would not fit): switching sets the tab's HTML again and
    restores its scroll. Each tab has its own history, language and scroll; the article
    cache and the image cache are shared. A hidden tab's HTML may be freed whenever memory
    is needed; it is fetched again when the tab is shown.
  - **Ctrl+click and middle-click open a link in a new tab**, so `UI_LINK`'s argument becomes
    a struct with the target, the modifiers and the button (an `sdk/ui` interface change,
    every caller updated in the same subtask; `web` can use it for tabs later). Rejected: no
    change (new tabs only from Ctrl+T), and a `ui_view_link_mods` getter (less clear).
  - **Search:** suggestions as you type (`opensearch`, 300 ms after the last key) in the left
    pane in place of the contents, not a popup (a WM popup would take the keyboard); Enter
    opens the exact title (redirects followed), else a results page (`list=search`).
  - **User-Agent** `AceWiki/1.0 (https://github.com/fortuna-computers/ace-of-clubs)`:
    Wikimedia's policy asks API clients for one with a contact, and blocks generic ones.
  - **Images:** no URL rewriting to other widths (Wikimedia limits thumbnail sizes); the
    widest `srcset` candidate that fits the view, else `src`, scaled down, never up. 40 an
    article, 1 MB a file, a 512 KB converted cache by URL (the web browser's limits).
  - **Back/Forward:** 50 history entries (language, title, scroll); the last 5 articles'
    cleaned HTML kept in memory (1 MB in all) for an instant Back.
  - **Links:** article links open in `wiki`; red links and `File:` links are not followed
    (status line); other links go to `/sys/wm/web URL` when installed (the RSS rule).
  - **Pictures as built (17.15e, 2026-12-21):** the picture fetcher is parallel 2 (as planned).
    A failed `ui_view_set_image` (ENOSPC, over the view's 192 KB) already answers the request, so
    no `ui_view_image_failed` follows it (it was logged "already answered"). `images N in N ms`
    is its own stderr line, written when the last picture is in, because pictures arrive after
    the page's timing line. A cached picture is the conversion for the first box it was asked for.
- **2026-12-21, Articles too big to open whole (18.11.2).** (Andre.) Errors say what failed: a body cut at 4 MB is "over 4 MB", a cJSON allocation failure is "out of memory", only real bad JSON is "not JSON" (with the byte offset). An article that is too big or out of memory in whole mode reloads once by sections (as `load = sections`, for that load only; the option is unchanged) with a status line saying so. Why: section mode already fetches a page in small parts; the user gets the article instead of an error. Plan: `wiki-big-article.md`.
- **2026-12-21, Pictures convert on the view's worker (18.16.7b).** (Andre.) `got_image` hands each box's bytes to `ui_view_set_image_data`; `on_image_done` (from `UI_IMAGE_DONE`) copies the first shown FVB per URL into `wiki_imgcache`. The `images N in ms` line counts downloads only, not conversions, so it does not wait for the worker. The conversion lists are capped at `IMG_PER_PAGE`; past it a picture is shown but not cached. Why: the UI thread no longer stalls while a picture decodes (18.16.6, entry in `document.md`).
- **2026-12-21, A picture's `File:` link opens in the web browser (commit 9f69f997).** (Andre.) `File:` (and `Image:`, `Ficheiro:`, `Arquivo:`, `Imagem:`) links are `WIKI_LINK_EXTERNAL`: `on_link` builds `https://<lang>.wikipedia.org/wiki/<page>` from the relative `./File:...` href and hands it to the browser, instead of showing the full picture in the Image Viewer. The other namespaces still say "Not followed" (and are drawn in the inactive link color, 18.11.3b).

## Open questions
