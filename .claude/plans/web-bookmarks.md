# Plan: default web bookmarks (17.5f). Effort S.

Goal: a first-time user of `web` finds a Bookmarks menu full of sites that load fast and look
good in our browser. Decision: web.md "Default bookmarks (17.5f)". Needs 17.5e2 (`web_marks`,
the Bookmarks menu; plan `web-browser.md`) and 17.18a (descriptions, `bm_load_or_default`; ui.md
"Bookmark descriptions and ROM defaults (17.18)", plan `default-bookmarks.md`).

## Steps

1. **Check the candidates from the PC** (not the board): for each URL below,
   `curl -sL -A 'Mozilla/5.0 (compatible; AceWeb/1.0)' -o page -w '%{http_code} %{size_download}'`
   and look at the page: status 200, HTML under 300 KB, the main text present in the HTML
   (not built by JavaScript), charset UTF-8 or ISO-8859-1/Windows-1252 (the ones `web`
   converts). Drop a failing one; replace it only with a site of the same kind that passes.
   Write what was kept and dropped, with sizes, in the commit message.

   | Title | URL |
   |---|---|
   | DuckDuckGo HTML | `https://html.duckduckgo.com/html/` |
   | Wiby (search for simple pages) | `https://wiby.me/` |
   | 68k.news | `http://68k.news/` |
   | 68k.news Brasil (Brazilian news in Portuguese) | `http://68k.news/index.php?loc=BR` (check the edition parameter on the site; the language follows the edition) |
   | CNN Lite | `https://lite.cnn.com/` |
   | NPR Text | `https://text.npr.org/` |
   | Legible News | `https://legiblenews.com/` |
   | LWN.net (Linux news) | `https://lwn.net/` |
   | Hacker News | `https://news.ycombinator.com/` |
   | Lobsters | `https://lobste.rs/` |
   | Wikipedia | `https://en.m.wikipedia.org/` |
   | Project Gutenberg | `https://www.gutenberg.org/` |
   | textfiles.com | `http://textfiles.com/` |
   | The first website (CERN) | `http://info.cern.ch/` |

   Andre asked for exactly one Brazilian news site (in Portuguese) and one Linux news site.
   If the 68k.news Brasil edition fails, use Agência Brasil (`https://agenciabrasil.ebc.com.br/`);
   if LWN fails, Linux Today (`https://www.linuxtoday.com/`). Titles are UTF-8.
2. `programs/etc/web/bookmarks`: the list in `sdk/util/bookmarks.h`'s format (URL, a tab, the
   title, a tab, a one-line description saying what the site is), one per line, in the order
   above; titles explain themselves within 40 bytes ("68k.news: world news"). Add `etc/web` to
   `rom_subdirs` (`kernel/main/rom.cmake:283`, as `etc/httpd`).
3. `web_marks` (17.5e2): load with `bm_load_or_default(list, "$HOME/.web-bookmarks",
   "/sys/etc/web/bookmarks", &rom)` and log one stderr line when the defaults were loaded, as
   `gopher_marks` does after 17.18b. Saving already goes to the `$HOME` file.
4. Docs: `doc/user/apps/gui/web.md`, Bookmarks section: the defaults, where they come from,
   that deleting them is kept. Module file `web.md`: Code map line for the ROM file.

## Tests
- Host: none new (`bm_load_or_default` is tested in `sdk/util/test/test_bookmarks.c`, 17.18a).
- Board `test/board/web.t`: `/sys/etc/web/bookmarks` exists and every line has two tabs with text
  between them (`grep -c` of the good lines equals `wc -l`).
- Hand (COVERAGE "Checks by hand", `web.t`): open each default from the menu on the board;
  note any that look bad, and Portuguese accents shown right.

## Open
- Sites change: a default that stops working is fixed by editing the file (no code).
