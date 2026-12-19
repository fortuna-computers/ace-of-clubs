# Plan: the Gemini window `gemini` (17.19c1, 17.19c2, 17.19d)

Goal: a GUI Gemini browser in `[Internet]`, built like `gopherwin`. Decisions: gemini.md
"Gemini browser (17.19)" (read it first). Needs 17.19a-b (`gemini-base.md`: `sdk/gemini`,
`ace_tls_info`'s fingerprint). 17.19d needs 17.18a (`bm_load_or_default`; plan
`default-bookmarks.md`).

Start from `programs/wm/gopherwin/` (read `doc/user/apps/gui/gopher.md` and the Code map in
`modules/apps/gopher.md`): its window, toolbar, menus, `show`/`go`/`fetch`/`commit`,
`on_msg`, `on_image`, Find, Save and `spawn` (`gopherwin.c:147`) are the model. Copy and adapt;
do not make the two programs share code (decision: one protocol per program). Keep each new file
under ~700 lines (`gopherwin.c` is 1,121).

## 17.19c1 Window, pages, navigation, status codes. Effort M.

Files in `programs/wm/gemini/`:
- `gemini_job.[ch]`: as `gopher_job` (16 KB stack thread, message pipe, cancel pipe; memory
  and file modes), around `gemini_fetch`. `gemini_job_start(const gemini_url_t *u, const
  gemini_known_list *known, int *msg_fd)`: the job keeps a private copy of the store and its
  trust callback answers from `gemini_known_check` (GK_CHANGED stops it; the others go on).
  `gemini_job_finish` also gives the `gemini_resp_t` and the verdict. No UI calls.
- `gemini_md.[ch]`, pure: `char *gmd_page(const char *body, size_t len, const gemini_url_t
  *base, size_t *md_len)` turns gemtext into Markdown with `gemini_text_next`: headings `#`,
  `##`, `###`; items `- `; quotes `> `; a pre block as a fenced code block (runs of spaces as
  U+00A0, as `gopher_md`'s `gmd_text`; a body line that is itself a fence gets a longer fence);
  each text line its own paragraph, a blank line one U+00A0 paragraph; each link a paragraph
  `[TEXT](ABSOLUTE-URL)` (resolved with `gemini_url_resolve`; empty text shows the URL; a link
  to another scheme gets ` (SCHEME)` after the text). Markdown special characters in text are
  escaped (copy `gopher_md.c`'s escaping); invalid UTF-8 is read as Latin-1 (`gmd_utf8`'s
  rule). `char *gmd_plain(...)` (other `text/*` as one code block) and `gmd_error(int status,
  const char *meta, const char *url)` (a heading with the status text, the meta, the URL).
- `gemini_hist.[ch]`: Back/Forward stacks of `{ char url[1100]; int scroll; char *md; size_t
  md_len; }` (`md` NULL: fetch again), capped at 50 each, oldest dropped; as `gopher_hist`.
- `gemini.c`: `main` (`gemini [URL]`, usage exit 2, no WM exit 1, as `gopherwin`), window
  "Gemini - URL", toolbar Back, Forward, Reload, Stop, Home, address box; menus File (Open
  Location Ctrl+L, Quit), Edit (Copy, Select All, Copy Page URL), Go (Back Alt+Left, Forward
  Alt+Right, Reload F5/Ctrl+R, Stop Esc, Home Alt+Home), Help (opens the help page, as
  `start_help`). The status line: "Loading URL... N KB", "N lines, N links", errors.
  Loads `~/.gemini-known-hosts` at start (`$HOME` unset: an empty store, nothing saved, one
  stderr line) and, in this subtask, saves on GK_NEW and GK_EXPIRED_REPLACED (stderr
  `gemini: HOST:PORT: certificate replaced an expired one`); GK_CHANGED shows an error page
  "Certificate changed" for now (the dialog is 17.19c2).
  Status handling: 10/11 `ui_input_box_run` (as `ask_query`, `gopherwin.c:521`; masked for
  11), Cancel leaves the page as it was; 3x: follow, counting, at most 5, only `gemini://`
  targets (else an error page naming the target); the history gets the final URL only; 4x-6x:
  `gmd_error` page (in the history like any page, Reload refetches); 2x by MIME: `text/gemini`
  and other `text/*` shown, anything else: "Not yet: TYPE" on the status line (17.19c2 adds
  Save and images). Links: `gemini://` (and relative) navigate; `gopher://` spawns
  `/sys/wm/gopherwin URL`; `http`/`https` spawn `/sys/wm/web URL` if that file exists, else
  copy the URL and say "Copied: URL (no web browser)"; anything else copies with "Copied: URL".
  Config `gemini.home` (`ace_config_get("gemini", "home", HOME_DEFAULT, ...)`, as
  `gopherwin.c:857`), default `gemini://geminiprotocol.net/`.
- Build: `kernel/main/rom.cmake`: `program_sources_gemini ${ACE_UI_BM_ONLY} ${ACE_GEMINI}`,
  `program_uses_gemini uiview` (as `gopherwin`, line 140), stack 32 KB as `gopherwin` (measure
  if the debug link allows; record in COVERAGE). Start menu: `Gemini = /sys/wm/gemini` after
  Gopher in `programs/etc/start.menu:27`. `doc/user/apps/gui/gemini.md` (new page, in
  `doc/README.md` and the GUI apps list): usage, window, links, status codes, menus and keys,
  certificates (first visit stored; change refused until 17.19c2), limits. Module file Code map.

Tests:
- Host `programs/wm/gemini/test/test_gemini_md.c` (in `test/host.mk`, run through
  `sdk/ui/view/view_markdown.c` as `test_gopher_md`): every line kind; a link with no text;
  `*`, `_`, `[`, `` ` `` in text escaped; a pre block holding `` ``` `` inside another fence;
  Latin-1 bytes; a relative link resolved; a `https:` link labelled; the error page.
- Host `test_gemini_hist.c`: push, pop, cap of 50, `md` freed on drop.
- Board `gemini.t` grows: `gemini a b` exit 2, `gemini http://x` exit 1 with the message, no
  WM exit 1; with the WM (as `gopherwin.t`): the window is listed as "Gemini - ..." with a URL
  on a refused loopback port, and the error is on stderr; the WM refused nothing.
- `test_gemini.py`: none new (the window cannot be driven); by hand (COVERAGE "Checks by
  hand"): the ten capsules, Kennedy's search box (status 10), a redirect, Back/Forward, Stop
  during a slow page, a gopher link opening gopherwin.

## 17.19c2 Certificate dialog, Page Info, Find, Save, images. Effort M.

1. **Changed certificate:** on GK_CHANGED, `ui_message_box_run` "The certificate of HOST
   changed. The old one expires DATE. Trust the new one?" (Yes/No, warning icon). Yes:
   `gemini_known_set` with the new fingerprint and `not_after`, save, fetch again (one retry
   only). No: the error page "Certificate changed", Reload asks again.
2. **Page > Info** (new menu Page, Ctrl+I): a message box with URL, status and meta, TLS version
   and cipher, subject, fingerprint (hex in groups of 4), trust state ("first seen", "known",
   "changed, accepted", "replaced an expired one"). Kept per history entry (pages restored
   from history show the values of their fetch).
3. **Find** (Ctrl+F, F3) and **File > Save Page As...** (raw body kept as `gopherwin`'s
   `save_page`; a restored page fetches again into the file), copied from `gopherwin`.
4. **Other MIME types:** `image/*` shown in place as a one-image page (copy `show_image`,
   `on_image`, `image_failed` from `gopherwin.c:319-775`); anything else: the Save dialog with a
   name from the URL's last segment, downloaded by the job's file mode with progress.
5. Docs: `gemini.md` user page (Certificates, Page Info, Find, Save, images). Code map.

Tests:
- Host: none new beyond c1's (the dialog and Info are UI).
- `test_gemini.py`: none new.
- By hand (COVERAGE): a changed certificate (the Pi server from `test_gemini.py` started by
  hand with certificate A, then B): the dialog, No then Reload then Yes; Page Info on a known
  and a first-seen capsule; Find; Save of a gemtext page and of a binary; an image link
  (`gemini://gemi.dev/xkcd/` has comic images).

## 17.19d Bookmarks, ROM defaults, links into Gemini. Effort S.

1. `gemini_marks.[ch]`: copy `gopher_marks.[ch]` (`$HOME/.gemini-bookmarks`); load with
   `bm_load_or_default(list, path, "/sys/etc/gemini/bookmarks", &rom)` and one stderr line
   when the defaults were loaded (`gemini: bookmarks: defaults from /sys/etc/gemini/bookmarks`).
   Bookmarks menu: Add Bookmark (Ctrl+D; default title the link text, else the page's first
   `#` heading, else the URL without `gemini://`), Organize Bookmarks..., the first 30 names,
   as `gopherwin`.
2. `programs/etc/gemini/bookmarks` (URL, tab, title, tab, description; UTF-8; this order); add
   `etc/gemini` to `rom_subdirs` (`kernel/main/rom.cmake:359`). Re-check each from the PC first:
   `printf 'URL\r\n' | openssl s_client -quiet -connect HOST:1965 -servername HOST` must start
   with `20 text/gemini`, and the key must be at most 8,192 bits RSA or ECDSA
   (`openssl s_client ... </dev/null | grep 'Server public key'`); drop a failing one and say
   so in the commit message.

   | Title | URL | Description |
   |---|---|---|
   | Project Gemini | `gemini://geminiprotocol.net/` | The protocol's home: what Gemini is, the spec, software. |
   | Kennedy: search Gemini | `gemini://kennedy.gemi.dev/` | Full-text search engine for Geminispace. |
   | CAPCOM: what's new | `gemini://gemini.circumlunar.space/capcom/` | Latest posts gathered from Gemini feeds. |
   | Station: social | `gemini://station.martinrue.com/` | A small social network made for Gemini. |
   | Geminispace BBS | `gemini://bbs.geminispace.org/` | Forum about Gemini and anything else. |
   | Midnight Pub | `gemini://midnight.pub/` | A quiet virtual pub of posts and replies. |
   | Gemipedia: Wikipedia | `gemini://gemi.dev/cgi-bin/wp.cgi/` | Wikipedia articles as gemtext, with search. |
   | NewsWaffle: news | `gemini://gemi.dev/cgi-bin/waffle.cgi/` | News websites turned into gemtext. |
   | Cosmic Voyage: sci-fi | `gemini://cosmic.voyage/` | Shared science-fiction story written by its members. |
   | Ploum: a gemlog | `gemini://ploum.net/` | Popular gemlog on free software and technology. |

3. **Links into Gemini:** `gopherwin` `open_url` (`gopherwin.c:677`): an `h` item whose URL
   starts `URL:gemini://`, and a `gemini://` address typed in the address box, spawn
   `/sys/wm/gemini URL`. `web`: if `programs/wm/web/` exists by then (17.5), a `gemini://` link
   does the same; if not, add a line to `.claude/plans/web-browser.md` 17.5c1 asking for it.
4. Docs: `doc/user/apps/gui/gemini.md` Bookmarks (the defaults, the `$HOME` file, how to get
   them back: delete `$HOME/.gemini-bookmarks`); `doc/user/apps/gui/gopher.md` Links
   (`gemini://` opens Gemini). Code map: `gemini_marks`, the ROM file.

Tests:
- Board `gemini.t`: `/sys/etc/gemini/bookmarks` exists, every line has two tabs with text
  between them (`grep -c` of good lines equals `wc -l`), 10 lines; with `HOME` an empty temp
  folder the window starts, stderr has the "defaults from" line, and afterwards there is still
  no `.gemini-bookmarks`.
- `gopherwin.t`: none (spawning needs a click).
- By hand (COVERAGE): the menu lists the ten; open each on the board; Organize shows the
  descriptions; delete one, restart, it stays deleted; a gopher `URL:gemini://` item opens
  Gemini.

## Open
- Emoji (many capsules use them in links) draw as the font's missing glyph; a substitution
  table could come later if they look bad.
- Client certificates (6x) are out; Astrobotany and some services need them.
