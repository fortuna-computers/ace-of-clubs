# Guardian news (`/sys/wm/news`, task 17.16)

The GUI program `news` (`programs/wm/news/`): headlines and articles from the Guardian Open
Platform API (`content.guardianapis.com`, JSON through cJSON). Behavior:
`doc/user/apps/gui/news.md` (written by 17.16b). Plan: `news.md` (17.16a-c).

## Code map

(Written by 17.16a and extended by each 17.16 subtask.)

- `programs/wm/news/news_api.[ch]` (17.16a): pure. The sections table, URL builders
  (`news_url_list`, `news_url_article`), JSON readers on cJSON (`news_parse_list`,
  `news_parse_article`), `news_id_from_url`.
- `programs/wm/news/news_job.[ch]` (17.16a): one request on a worker thread (`http_run`), messages
  through a pipe, cancel pipe, a 1 MB cap; the HTTP status passes through (4xx too).
- `programs/wm/news/news_page.[ch]` (17.16b): pure. `news_page_html`: an article as HTML for `ui_view`
  (17.16c: the `main` picture HTML before the body).
- Pictures (17.16c): `news.c` uses the RSS reader's `programs/wm/rss/rss_images.[ch]` (18.16.7c: pictures convert on the view's worker, `on_image_done` stores via `rss_images_converted`; queue, 40 a
  page, 512 KB cache; `rom.cmake` adds the file and `-I`, no copy) with one more `news_job` for the
  fetch and `img_convert` on the UI thread. Not board-tested (the battery cannot select a headline).
- `programs/wm/news/news.c` (17.16b): the window (search box, sections, headlines, `ui_view`), one
  request at a time through `news_job`, the 20-article cache, the key message box, links to
  `/sys/wm/web`. Build: `rom.cmake` (`program_sources_news`, stack 32 KB, peak not measured).
- `programs/wm/news/test/`: `test_news_page.c` (host), `test_news_api.c` with `fixtures/` (hand-written from the API's
  documented shape: the `test` key answered 401 on 2026-12-19, so no real answer could be fetched;
  compare with a real one once a key exists), `test_news_job.c` (loopback server).

## Decisions

- **2026-12-19, Guardian news (17.16).** Andre's choices:
  - **API key:** the setting `news.api_key` in `system.conf`, built-in value `test` (the
    Guardian's shared test key), so the program works out of the box. A user puts in their
    own free developer key with `config set news.api_key KEY` or the program's News >
    API Key... item (`ace_config_set`). An empty key, or a 401/403 answer, opens a message
    box that says how to get a key and where to set it. A 429 (rate limit) only gets a
    status-line message. Why `system.conf` and not a `$HOME` file: it is where the other
    per-system settings and secrets (`remote.password`) live, and `config` edits it.
  - **Structure: everything inside the program**, no `sdk/` library: `news_api` (pure: URL
    builders, JSON to structs), `news_job` (worker thread), `news_page` (article to HTML),
    `news.c` (window). Why: nothing else needs the Guardian API. It moves to `sdk/` only if
    a CLI or Lua binding ever does.
  - **JSON: cJSON**, vendored by 17.15 (the Wikipedia program). 17.16 depends on that
    subtask and does not vendor its own parser.
  - **Fetching:** the program's own worker job, one HTTPS request at a time, with Stop (the
    shape of gopherwin's `gopher_job`). It does not depend on 17.5. Gzip comes when 17.5b
    adds it to `sdk/http`.
  - **Window:** three panes, like the RSS reader: sections, headlines (Time, Headline), the
    article in a `ui_view`. A search box sits above them and a status line below.
    **Sections** come from a fixed table in the code (Latest plus 16 sections), not from
    `/sections` (70+ entries, mostly noise). Headlines come 30 to a page, newest first,
    with a "More..." row that appends the next page. Search covers all sections.
  - **Article:** headline, standfirst, byline and date, body, and a link to theguardian.com.
    The last 20 articles are cached in memory. No Back/Forward.
  - **Links:** a theguardian.com article link opens inside `news` (17.16c). Other links open
    in `/sys/wm/web` when installed. Copy Link is always there.
  - **Images (17.16c):** fetched one at a time by the worker, with the RSS reader's limits
    (modules/apps/rss.md "RSS reader (17.14)").
  - **English only:** the Guardian has no Portuguese content. A `news.edition` setting
    (uk/us/au/international) is a possible later task, not planned.
