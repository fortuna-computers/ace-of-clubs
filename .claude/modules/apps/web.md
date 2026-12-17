# Web browser `web` (task 14.3)

A GUI web browser that renders a subset of HTML, including basic forms, in the `ui_md` view, and has
an optional reader view through a third-party Markdown service. It is built on a new SDK HTTP
library (`sdk/http/`, `modules/apps/http.md`) and an HTML front end for `ui_md` (`sdk/ui/md/`,
`modules/apps/markdown.md`). Plans: `web-http.md` (14.3a-c), `web-html.md` (14.3d-g),
`web-browser.md` (14.3h-j). Behavior goes in `doc/user/apps/gui/web.md` (written by 14.3h).

## Code map
`programs/wm/web/` (`/sys/wm/web`; sources in `kernel/main/rom.cmake`: `ACE_UI_MD` + `ACE_HTTP`):
- `web.c`: the window (toolbar, `ui_md` view, status line), menus, navigation and the history use; link, address and form (`UI_FORM`) handling, the cookie jar (load/save), the download flow (file dialog, second request into the file).
- `web_load.[ch]`: one request (`web_req`: GET or POST, jar, save path) on a C11 thread (`http_run`), done pipe watched by the UI, cancel pipe, 4 MB cap; a non-showable type stops at the headers (`download`), a save job streams to a file.
- `web_util.[ch]`: pure parts, host-tested in `test/test_web.c`: history, `web_address`, `web_input` (address field and search), `web_form_request`, `web_download_name`, `web_resolve`, Content-Type, the notice/error/plain HTML pages.
- Board test `test/board/web.t`; user page `doc/user/apps/gui/web.md`. Reader view (14.3j): `web.c` (`navigate_reader`, `show_reader`; `app.reader_on`/`app.reading`); the original page stays the current one, no cookies sent.

## Decisions

- **2026-12-16, Web browser (14.3).** (Andre, planning interview.)
  - **HTML is rendered on the Ace**, not by a proxy, because forms are needed: a proxy that
    returns Markdown (Jina Reader) drops every form field, and sites block or rate-limit it
    (tried 2026-12-16: DuckDuckGo showed a bot challenge, Wikipedia gave 429, httpbin.org is
    blocked for anonymous use). Text browsers like Lynx show that most pages work without a
    proxy; pages built by JavaScript don't.
  - **Reader view through a third-party service**: Ctrl+R fetches `https://r.jina.ai/<url>`
    (Markdown, ~56 KB for a 358 KB Wikipedia page) and shows it with `ui_md`'s Markdown path.
    No forms there. The service prefix is a setting (`[web] reader`), so it can be swapped.
    FrogFind was considered and gave only "Internet connection error" on 2026-12-16.
  - **Form fields inline in `ui_md`** (not a separate dialog, not a new `ui_html` widget):
    `ui_md`'s model and layout are extended; the HTML parser fills the same model as md4c does,
    so pages reuse the layout, scrolling, link focus and selection. Implementation pick (Claude):
    the layout reserves a box per field and the widget places real child widgets in it
    (`ui_field`, `ui_area`, `ui_check`, `ui_radio`, `ui_dropdown`, `ui_button`), moved when the
    page scrolls, so no editing code is duplicated.
  - **Our own HTML tokenizer** (not lexbor or gumbo): streaming and forgiving, skips the contents
    of `script` and `style`, has the common named entities and the numeric ones, and simple
    implied-close rules. No dependency and low memory; misnested pages may render a bit off.
  - **A new SDK HTTP library `sdk/http/`** (not a child `fetch` process, not a copy): fetch's
    `url.c`/`http.c` move there, with a blocking client (connect with timeout and cancel through
    `net_util`, TLS, redirects) and a cookie jar. `fetch` uses it, and its behavior and page stay
    the same.
  - **Blocking API, and the browser runs each request on a C11 thread**, handing the result to
    the UI loop through a pipe it watches: `ace_tls_start` blocks through the handshake even
    with `O_NONBLOCK` (`sdk/include/ace/tls.h:36`), and so does `getaddrinfo`, so a
    non-blocking state machine would still freeze the window. Stop cancels through the cancel fd.
  - Defaults (Andre "ok"): the program is `web` (`programs/wm/web/`, `/sys/wm/web`, Start menu
    "Web"). HTML v1: headings, p, br, hr, b/strong, i/em, code/pre, blockquote, ul/ol/li, dl,
    a, simple tables, `<title>` as the window title; images as alt text linked to the image
    URL; CSS ignored, `script`/`style` contents skipped, `noscript` shown, `iframe` as a link.
    Form controls: text, password (masked), search/email/url/number as text, hidden, checkbox,
    radio, select, textarea, submit/button; GET and urlencoded POST; multipart and file inputs
    shown disabled. Charsets: UTF-8, ISO-8859-1 and Windows-1252 converted, any other shown as
    is with a status note. Cookies saved in Netscape/curl format to `/sd/etc/web/cookies.txt`.
    The address bar takes a URL or words; words go to `[web] search` (default
    `https://html.duckduckgo.com/html/?q=%s`), fetched directly. Back, Forward, Reload, Stop,
    Home, Ctrl+L; 50 history entries in memory; no bookmarks. Limits: 4 MB per page, 10
    redirects, fetch's timeouts. User-Agent `Mozilla/5.0 (compatible; AceWeb/1.0)`. A link to
    anything other than HTML or plain text asks where to save it (file dialog). Tab cycles
    links and fields; Enter in a text field submits its form. Later tasks, not 14.3: images,
    bookmarks, a cookie manager.

- **2026-12-17, 14.3i.** A download is a second request: the first stops at the headers when the type is not HTML, text or Markdown (and the status is under 400), then the file dialog asks where, and the same request (POST body too) runs again into the file. Cheaper than a thread that waits for the UI. Back and Reload of a page that came from a POST load it with GET. Cookies are saved after every page load (session cookies are not saved, so the file is small), not only when changed: the jar has no change counter. Address field: a space, or no dot and no `host:port`, means a search.

- **2026-12-17, 14.3h.** An address without a scheme gets `https://` (words go to the search rule, 14.3i); other schemes are refused with a message. The fragment is kept apart and scrolled to after the load. Reload is not a history entry. A network error becomes an HTML error page and a history entry. The load thread uses `main`'s stack size (32 KB, peak not measured).
- **2026-12-17, 14.3j.** The reader service gets no cookies. Back, Forward, Home and links leave reader view; Reload keeps it. A service error (4xx) shows its body; a network error shows only in the status line. The `[web]` keys are in `configuration.md`, not in `system.conf`.

## Open questions
- The load thread's stack is unmeasured (OPEN_QUESTIONS "Web browser (14.3)").
