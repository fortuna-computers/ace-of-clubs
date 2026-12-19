# Plan: the Wikipedia program `wiki` (17.15c, 17.15d)

Goal: the window: search with suggestions, the article in `ui_view`, the contents pane,
links, Back/Forward (17.15c); then the cleanup, the other language, Random, the results page,
Options and the article cache (17.15d). Decisions: modules/apps/wiki.md "Wikipedia program
(17.15)"; this plan adds only what the code needs. Needs 17.15a (cJSON), 17.15b
(`http_fetch`). Images (17.15e), section mode (17.15f) and tabs (17.15g) come later: write
the window's state as **a tab struct** from the start (history, language, scroll, title,
HTML), with one tab, so 17.15g adds tabs without moving fields.

Read first: `programs/wm/gopherwin/gopherwin.c` (a window with a toolbar, a `ui_view`, a
worker answered through `ui_watch_fd`, Back/Forward with scroll, links to `web`) and
`modules/apps/gopher.md`'s Code map; `doc/developer/gui/ui-view.md` (HTML, `UI_LINK`,
headings: for HTML, a heading's anchor is its `id`, `sdk/ui/view/view_html.c:511`);
`programs/wm/mail/mail_options.[ch]` as a model of an Options dialog on `ace_config_*`
(`sdk/include/ace/config.h`).

Files (`programs/wm/wiki/`): `wiki.c` (window, tabs' state, menus), `wiki_api.[ch]` (URLs
and the JSON answers read into structs; pure, no I/O), `wiki_hist.[ch]` (a tab's history;
pure), `wiki_clean.[ch]` (17.15d; pure), `wiki_options.[ch]` (17.15d), `test/` (host tests,
`test/host.mk`). Build: `program_sources_wiki ${ACE_UI_VIEW} ${ACE_HTTP} ${ACE_CJSON}` and a
`program_stack_size_wiki` in `kernel/main/rom.cmake` (start at 32 KB, measure); Start menu
`programs/etc/start.menu` `[Internet]`: `Wikipedia = /sys/wm/wiki`.

API base `https://{lang}.wikipedia.org/w/api.php?format=json&formatversion=2&`, User-Agent
`AceWiki/1.0 (https://github.com/fortuna-computers/ace-of-clubs)`. Titles are
percent-encoded (spaces as `_` first, as the site does).

## 17.15c Window, search, article, contents, links, Back/Forward. Effort M.

1. `wiki_api`: builders `wiki_url_parse(lang, title)`
   (`action=parse&page=T&prop=text|sections|langlinks|displaytitle&redirects=1&disableeditsection=1&disabletoc=1&disablelimitreport=1`),
   `wiki_url_suggest(lang, text)` (`action=opensearch&search=T&limit=10&namespace=0`);
   readers `wiki_read_parse(json, len, wiki_article *out)` (title, displaytitle as plain text,
   html, langlinks `{lang, title}`, sections `{level, line, anchor, index}`; API errors
   `{"error":{"code":"missingtitle",...}}` give -1 and the code) and
   `wiki_read_suggest(json, len, ...)` (opensearch's array form: `[text, [titles], ...]`).
   One free function per struct. Each reader names what was missing in its error text.
2. `wiki_hist`: a stack of `{lang, title, anchor, scroll}`, 50 entries, Back/Forward/push
   (a push after Back drops the forward part), as gopherwin's history.
3. Window: toolbar (Back, Forward, search `ui_field`, Random (17.15d, disabled), language
   button (17.15d, disabled)); below it a `ui_split`: left a `ui_list` (contents, or
   suggestions while typing), right the `ui_view`; a status line. Menus: Article (Find
   Ctrl+F through `ui_view_find`, Copy Link, Open in Web Browser, Quit), View (Contents
   pane on/off), Wiki (Options, 17.15d). Title bar: "Wikipedia - TITLE".
4. One `http_fetcher` (parallel 1, 4 MB cap, 17.5a's pool shared with the image fetcher of
   17.15e) for API calls; each request's tag says what it is (article, suggest). A new
   article request clears the fetcher first (stale answers never land). Stop = Esc while
   loading (`http_fetch_clear`).
5. Search: each edit restarts a 300 ms `ui_timer`; on fire, fetch suggestions and fill the
   left list (title "Suggestions"); Down moves focus to the list; Enter on the field or a
   row opens the article; Esc, or opening an article, brings the contents back. Fewer than
   2 characters: no fetch, contents shown.
6. Article: `ui_view_set_html(view, html, len, "UTF-8")`, then the contents list from
   `ui_view_heading_*` (indented by level); a click scrolls with `ui_view_scroll_to_anchor`.
   Timing line on stderr: `wiki: TITLE fetch N ms (K KB) json N ms layout N ms`.
   `missingtitle`: the status line says "No article named TITLE" (17.15d turns it into the
   results page).
7. Links (`UI_LINK`): `#x` scrolls; `/wiki/T` or `./T` (Parsoid style) with no namespace
   prefix (no `:` before the first `/`, or a `:` prefix that is not a namespace: keep a
   small table of the en/pt namespaces: File/Ficheiro/Arquivo, Category/Categoria,
   Help/Ajuda, Wikipedia, Template/Predefinição, Special/Especial, Portal, Talk/Discussão)
   opens it (with `#anchor` scrolled after layout); a red link (`/w/index.php?...redlink=1`)
   or a namespace link: status line "Not followed: ..."; anything else (absolute, other
   wikis) runs `/sys/wm/web URL` when that file exists, else the status line says no browser
   is installed (the RSS rule, `modules/apps/rss.md`).
8. `wiki TITLE` on the command line opens it; without one, the view shows a one-line hint
   ("Type in the search box above, or Article > Random"). Language from `[wiki] lang`.
9. Docs: `doc/user/apps/gui/wiki.md` (new; in `doc/README.md` and the gui README),
   screenshot later (12.3 tools, COVERAGE hand check). Code map lines.

Tests (`programs/wm/wiki/test/test_wiki_api.c`, `test_wiki_hist.c`): fixtures in
`test/data/`, real answers saved on the PC with `curl` (the User-Agent above) and trimmed
by hand to a few KB (keep the structure): a parse answer (with sections, langlinks, a
displaytitle with `<i>`), a redirect, `missingtitle`, an opensearch answer, an empty
opensearch. Builders: spaces, `&`, `?`, `/`, UTF-8 (`São Paulo`) encoded right. Readers:
fields read; a missing `parse.text` is an error naming it; malformed JSON names the place.
History: push/back/forward, the forward part dropped, the 50 cap drops the oldest. Link
classifier (in `wiki_api`, pure): the cases of step 7, one assert each.

Board: COVERAGE hand checks (search, open, contents click, link, Back keeps scroll, Esc
stops); one smoke line in a `test/board/wiki.t` only if it can run without the window (a
`wiki --fetch TITLE` debug switch is not wanted: skip it, the host tests cover the logic).

## 17.15d Cleanup, other language, Random, results page, Options, article cache. Effort M.

1. `wiki_clean(const char *html, size_t len, const char *lang, size_t *out_len)` returns a
   new buffer. A small tag scanner (not a full parser) that tracks element nesting to drop
   whole elements by tag or class: `style`, `script`, `link`, `.mw-editsection`,
   `sup.reference`, `.reflist`, `.references`, `.mw-references-wrap`, `.navbox`,
   `.vertical-navbox`, `.navbox-styles`, `.metadata`, `.ambox`, `.noprint`, `.mw-empty-elt`,
   `.sistersitebox`. It drops a whole section (from its heading wrapper
   `div.mw-heading2`/`h2` to the next level-2 heading) whose heading text is one of: en
   References, Notes, External links, Further reading, Bibliography, Sources, Citations;
   pt Referências, Notas, Ligações externas, Bibliografia, Leitura adicional, Fontes. Math
   (`span.mwe-math-element`): keep only the fallback image's `alt` as text. Protocol-relative
   `src`/`href` (`//upload...`) get `https:`. Malformed nesting: never drop past the end of
   the enclosing element; when unsure, keep.
2. Results page: `missingtitle` or Enter on text that is not a title fetches
   `action=query&list=search&srsearch=T&srlimit=20&srprop=snippet`; `wiki_read_search`
   builds a small HTML page (title "Search: T", one link and snippet per hit, "No results"
   when empty) for the view.
3. Random: `action=query&list=random&rnnamespace=0&rnlimit=1` -> open the title.
4. Language: View > English / Portuguese (radio items) and the toolbar button: open the
   current article's langlink in the other language (a new history entry); greyed out when
   the article has no such langlink (or no article is open: then they just switch the
   language for the next search). The tab's language is used for every call.
5. Options (Wiki > Options): `lang` (English/Portuguese), `load` (Whole article / Section by
   section; the second takes effect in 17.15f, until then the option is shown disabled),
   `images` (check box; used by 17.15e); saved with `ace_config_set("wiki", ...)`.
6. Article cache: the last 5 articles' cleaned HTML by (lang, title), 1 MB in all, oldest
   evicted; Back/Forward and opening a cached title set it at once with the saved scroll.
7. Timing line gains `clean N ms (K KB -> K KB)`. Doc page updated. COVERAGE hand checks:
   a long article (Brazil / Brasil) both languages, timing lines noted in the commit.

Tests (`test_wiki_clean.c`, more in `test_wiki_api.c`): each dropped class once; nested
`div`s inside a navbox dropped with it and the text after kept; a section dropped up to
the next `h2` but not past it, and an `h3` inside it dropped with it; pt section names;
math alt kept; `//` URLs fixed; unbalanced input (a `div` never closed) keeps the rest;
empty input. Search reader: hits, empty, snippet HTML kept; random reader.

## Open

- Whether a full article is fast enough (timing lines on Brazil, World War II): if not,
  section mode (17.15f) as the default is Andre's call.
