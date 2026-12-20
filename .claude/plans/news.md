# Plan: Guardian news `news` (17.16a-c)

Goal: the GUI program `/sys/wm/news` (Start menu `[Internet]` > "News"): Guardian headlines by
section and by search, and the article as HTML in a `ui_view`, through the Guardian Open
Platform API. Decisions: modules/apps/news.md "Guardian news (17.16)". This plan adds only what
the code needs.

**Depends on 17.15's cJSON subtask** (the Wikipedia plan vendors cJSON; assumed here to be
`sdk/cjson/` with the build recipe `ACE_CJSON`. If 17.15 names it differently, follow 17.15).
Check `TASKS.md` before starting 17.16a: that subtask must be developed.

Read first: `programs/wm/gopherwin/gopher_job.[ch]` and
`programs/wm/gopherwin/test/` (the worker and its loopback host test), `sdk/http/http_client.h`
(`http_run`, `cancel_fd`), `doc/developer/gui/ui-view.md`, `sdk/include/ace/config.h`
(`ace_config_get/set`), `sdk/ui/ui.h:976-1015` (message box, input box). If 17.14b has been
developed, `programs/wm/rss/` is the closest model for the window; otherwise use gopherwin.

## The API (what the code talks to)

Base URL `https://content.guardianapis.com`; the env var `NEWS_API_URL` replaces it (test
only, e.g. `http://127.0.0.1:5302`; documented as such in the user page).
- List: `GET /search?api-key=K&format=json&page-size=30&page=N&order-by=newest&show-fields=trailText`
  plus `&section=ID` (a section) or `&q=WORDS` (search; URL-encoded). Answer:
  `{"response":{"status":"ok","currentPage":1,"pages":12,"results":[{"id":"world/2026/dec/19/x",
  "webTitle":"...","webUrl":"https://www.theguardian.com/world/2026/dec/19/x",
  "webPublicationDate":"2026-12-19T10:00:00Z","sectionName":"World news","fields":{"trailText":"..."}}]}}`
- Article: `GET /ID?api-key=K&format=json&show-fields=headline,standfirst,byline,body`. Answer:
  `{"response":{"status":"ok","content":{"id":..,"webTitle":..,"webUrl":..,"webPublicationDate":..,
  "fields":{"headline":..,"standfirst":"<p>..</p>","byline":..,"body":"<p>..</p>"}}}}`
- Errors: `{"response":{"status":"error","message":"..."}}` (400/404); a bad key gives 401/403
  (body `{"message":"Unauthorized"}` or similar); 429 for the rate limit.
- Before writing the fixtures, fetch real answers once from the PC with the `test` key
  (`curl 'https://content.guardianapis.com/search?api-key=test&page-size=3&show-fields=trailText'`)
  and trim them into `programs/wm/news/test/fixtures/`. Correct the shapes above if they differ.

Sections table (`news_api.c`, data, not code): Latest (no `section=`), World `world`, UK
`uk-news`, US `us-news`, Politics `politics`, Business `business`, Technology `technology`,
Science `science`, Environment `environment`, Sport `sport`, Football `football`, Culture
`culture`, Film `film`, Music `music`, Books `books`, Opinion `commentisfree`, Life & style
`lifeandstyle`.

## 17.16a `news_api` and `news_job`, host tests. Effort M.

1. **`programs/wm/news/news_api.[ch]`** (pure, no I/O):
   ```c
   typedef struct { const char *name, *id; } news_section;      // id NULL: Latest
   extern const news_section news_sections[]; extern const int news_section_count;
   // URLs, malloc'd; NULL and errno (ENOMEM). base: NEWS_API_URL or the default.
   char *news_url_list(const char *base, const char *key, const char *section_id,
                       const char *query, int page);              // one of section_id/query or neither
   char *news_url_article(const char *base, const char *key, const char *id);
   typedef struct { char *id, *title, *url, *trail; time_t date; } news_head;
   typedef struct { news_head *v; int n, page, pages; } news_list;
   typedef struct { char *id, *url, *headline, *standfirst, *byline, *body; time_t date; } news_article;
   // 0, or -1 with err: "bad JSON at byte N", "API error: <message>", "no results field".
   int news_parse_list(const char *json, size_t len, news_list *out, char *err, size_t n);
   int news_parse_article(const char *json, size_t len, news_article *out, char *err, size_t n);
   void news_list_free(news_list *l); void news_article_free(news_article *a);
   // "https://www.theguardian.com/world/2026/dec/19/x" -> "world/2026/dec/19/x"; NULL if not one.
   char *news_id_from_url(const char *url);                      // used by 17.16c
   ```
   Missing optional fields become empty strings, not NULL. Dates: RFC 3339 (`Z`) to `time_t`
   with `timegm`; 0 when unparseable. Strings stay as the API gives them (HTML in
   `trail`/`standfirst`/`body`; plain text in titles).
2. **`programs/wm/news/news_job.[ch]`**: `gopher_job`'s shape (one thread per request, 16 KB
   stack, message pipe, cancel pipe as `http_run`'s `cancel_fd`, no UI calls):
   ```c
   typedef enum { NJ_PROGRESS, NJ_DONE, NJ_FAILED, NJ_CANCELLED } nj_kind;
   typedef struct { nj_kind kind; size_t total; } nj_msg;
   news_job *news_job_start(const char *url, int *msg_fd);       // NULL and errno
   void news_job_cancel(news_job *j);
   // NJ_DONE: *body/*len (malloc'd, NUL-terminated) and *status (HTTP status, also for 4xx:
   // the caller parses the API's error JSON). NJ_FAILED: err = http_run's message.
   void news_job_finish(news_job *j, char **body, size_t *len, int *status, char *err, size_t n);
   #define NEWS_MAX_ANSWER (1024 * 1024)                          // larger: NJ_FAILED "answer over 1 MB"
   ```
   `max_redirects = 3`, `User-Agent: ace-news/1`, no `Accept-Encoding` (open: gzip with 17.5b).
3. **Build:** a host-test target for both (as gopherwin's tests in `make test`), linking
   cJSON's source. No program yet.
4. **Docs/maps:** Code map in `modules/apps/news.md` (the two files, the fixtures).

**Tests (17.16a).** Host `test_news_api`: URL building (section, query with spaces and `&`
encoded, page 2, Latest without `section=`); parse the list fixture (count, id, title, date,
trail; `page`/`pages`); article fixture (all fields); a missing `fields` object gives empty
strings; the API error answer gives "API error: ..."; truncated JSON gives "bad JSON";
`news_id_from_url` for an article URL, a `http://` one, one with `?query`/`#frag` (dropped),
and a non-Guardian host (NULL). Host `test_news_job`: a loopback server thread answers 200
(plain and chunked), 401 (status passed through with the body), a redirect, an answer over
1 MB (NJ_FAILED), and a stall cancelled (NJ_CANCELLED within 1 s).

## 17.16b The window. Effort M.

1. **`programs/wm/news/news_page.[ch]`** (pure): `char *news_page_html(const news_article *a,
   size_t *len)`: `<h1>` headline (else `webTitle`), standfirst as given, a line "byline,
   date" (local time `%Y-%m-%d %H:%M`), `<hr>`, body, `<hr>`, `<a href=URL>Read on
   theguardian.com</a>`. Plain text escaped. malloc'd; NULL on ENOMEM.
2. **`programs/wm/news/news.c`**: window about 720x460, resizable. Menu bar: News (Refresh F5,
   Stop Esc, API Key..., Quit), Article (Open in Browser Enter, Copy Link). A toolbar row with
   a search `ui_input` and a Search button (Enter searches; empty: back to the section). Two
   `ui_split`s: sections `ui_list` (the table), headlines `ui_list` with columns Time
   (`%H:%M` today, else `%d %b`) and Headline, then the `ui_view`; a status line.
   - Key: `ace_config_get("news", "api_key", "", ...)`. Empty, or a 401/403 answer, opens a
     message box: "The Guardian needs an API key. Get a free one at
     https://open-platform.theguardian.com/access/ and set it with News > API Key... or
     `config set news.api_key KEY`." API Key... is an input box prefilled with the key that
     saves it with `ace_config_set` and refreshes. 429: status "Rate limit reached (the
     `test` key is shared; set your own key)".
   - One job at a time; a new request cancels the running one (latest wins). At start,
     Latest is selected and fetched. Selecting a section fetches page 1 (lists are not
     cached; F5 refetches). The last row "More..." (when `page < pages`) fetches the next
     page and appends it.
   - Selecting a headline shows its article: from the cache (the last 20 `news_article`, by
     id, oldest dropped) or fetched. Scroll to top.
   - `UI_LINK` and Open in Browser: as the RSS plan (`rss-app.md` 17.14b step 3: absolute
     `http(s)` only, relative links resolve against the article URL, spawn `/sys/wm/web URL`
     if `access(X_OK)`, else status "No web browser installed (/sys/wm/web)"; reap
     children). Copy Link: `ui_clip_set_text`. `UI_IMAGE`: `ui_view_image_failed` (until 17.16c).
   - Status: "Loading World... 12 KB", then "30 headlines, 12 KB, 0.9 s" or the error.
   - stderr log lines (for the board test): `news: GET <path without api-key>: <status>,
     <bytes> bytes, <ms> ms` and `news: <path>: <err>`. Never log the key.
   - `news` takes no arguments (`usage: news`, exit 2); no WM: exit 1, as gopherwin.
3. **Settings:** `[news]` section in `programs/etc/system.conf`: `# the Guardian API key
   (https://open-platform.theguardian.com/access/); test: the shared test key` /
   `api_key = test`.
4. **Build:** `rom.cmake`: `program_sources_news` with `${ACE_UI_VIEW} ${ACE_HTTP}
   ${ACE_CJSON}`; stack 32 KB to start, measure the peak with the watermark and note it in the
   comment and the Code map. Start menu: `News = /sys/wm/news` under `[Internet]`
   (`programs/etc/start.menu`).
5. **Docs:** `doc/user/apps/gui/news.md` (window, menus, keys, the key and its limits,
   `NEWS_API_URL` as a test knob, what it doesn't do), linked from `doc/README.md` and the GUI
   apps index; `news.api_key` row in `doc/user/configuration.md`'s settings table. Code map.

**Tests (17.16b).** Host `test_news_page`: escaping in headline and byline, missing headline
falls back to the title, date 0 leaves the date out, output passes through `ui_view`'s HTML
builder without error. Board `test/board/news.t` (`% needs card`, modelled on
`gopherwin.t`): usage (exit 2); no WM (exit 1); `NEWS_API_URL=http://127.0.0.1:5302` with
`nc -l 5302` answering a fixture list: the request line starts `GET /search?` and holds
`api-key=test` and `page-size=30`; the log line says `200`; a refused port leaves the window
up with an error log line; `config get news.api_key` prints `test`. Hand checks (COVERAGE
"Guardian news"): the look, sections, More..., search, the key message box (set the key
empty), a real article with the `test` key.

## 17.16c Images and in-app Guardian links. Effort S.

1. `UI_IMAGE`: fetched by the program's worker one at a time after the article (a second
   `news_job` queue for images), with the RSS reader's limits (40 an article, 1 MB a file, a
   512 KB converted cache by URL; read `rss-more.md` 17.14e or, if developed,
   `programs/wm/rss/`'s image code, and share by copying the small queue only if it is not
   already in `sdk/`). Decoded with `img_decode_fit` to the view's width. Ask for the
   article's main picture with `show-fields=...,main`, which is HTML with a `<figure>`, shown
   before the body.
2. `UI_LINK` to a theguardian.com article (`news_id_from_url` not NULL) loads it in `news`
   instead of the browser.
3. **Docs:** the user page gets images and in-app links.

**Tests (17.16c).** Host: `news_page_html` places `main` before the body. Board `news.t`:
an article fixture with one `<img>` at `http://127.0.0.1:5302/a.png` makes a `GET /a.png`
request. Hand check: pictures in a real article, a link to another Guardian article opens
in place.

## Open

- Gzip (`Accept-Encoding`) once 17.5b is in `sdk/http`: Guardian answers shrink about 4x.
- An edition setting (`news.edition`) for Latest: not planned (Andre, 2026-12-19).

Note (17.15g1): `UI_LINK`'s argument is a `const ui_view_link *` (`->target` is the string, plus `mods` and `button`), not a `const char *`.
