# Plan: default web bookmarks (17.5f). Effort S.

Goal: a first-time user of `web` finds a Bookmarks menu full of sites that load fast and look
good in our browser. Decision: web.md "Default bookmarks (17.5f)". Needs 17.5e2 (`web_marks`,
the Bookmarks menu; plan `web-browser.md`).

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
   | 68k.news Brasil | `http://68k.news/index.php?loc=BR` (check the edition parameter on the site; the language follows the edition) |
   | CNN Lite | `https://lite.cnn.com/` |
   | NPR Text | `https://text.npr.org/` |
   | Legible News | `https://legiblenews.com/` |
   | BBC News Brasil | `https://www.bbc.com/portuguese` |
   | Agência Brasil | `https://agenciabrasil.ebc.com.br/` |
   | Hacker News | `https://news.ycombinator.com/` |
   | Lobsters | `https://lobste.rs/` |
   | Wikipedia | `https://en.m.wikipedia.org/` |
   | Wikipédia em português | `https://pt.m.wikipedia.org/` |
   | Project Gutenberg | `https://www.gutenberg.org/` |
   | textfiles.com | `http://textfiles.com/` |
   | The first website (CERN) | `http://info.cern.ch/` |

   Brazilian news (Andre asked for it): if both BBC News Brasil and Agência Brasil fail, try
   Poder360 (`https://www.poder360.com.br/`) and Folha (`https://www.folha.uol.com.br/`); keep
   at least the 68k.news Brasil edition. Titles are UTF-8 (`Wikipédia`, `Agência`).
2. `programs/etc/web/bookmarks`: the list in `sdk/util/bookmarks.h`'s format (URL, a tab, the
   title, one per line), in the order above. Add `etc/web` to `rom_subdirs`
   (`kernel/main/rom.cmake:283`, as `etc/httpd`).
3. `web_marks` (17.5e2): when `$HOME/.web-bookmarks` does not exist, `bm_load` the ROM file
   instead; a missing or unreadable ROM file leaves the list empty and writes one stderr line
   naming the file and the error. Saving (Add, Rename, Move, Delete) always writes the `$HOME`
   file, so it exists from then on. Keep the ROM path a parameter of the load function so the
   host test can point it at a temp file.
4. Docs: `doc/user/apps/gui/web.md`, Bookmarks section: the defaults, where they come from,
   that deleting them is kept. Module file `web.md`: Code map line for the ROM file.

## Tests
- Host (`programs/wm/web/test/`, the `web_marks` test 17.5e2 added, or a new one): no home file
  -> the ROM file's entries; no home file and no ROM file -> empty, no error return; home file
  present (even empty) -> it wins, the ROM file is not read; a change after loading the
  defaults writes the home file with every default in it.
- Board `test/board/web.t`: `/sys/etc/web/bookmarks` exists and every line has a tab with text
  on both sides (`grep -c` of the good lines equals `wc -l`).
- Hand (COVERAGE "Checks by hand", `web.t`): open each default from the menu on the board;
  note any that look bad, and Portuguese accents shown right.

## Open
- Sites change: a default that stops working is fixed by editing the file (no code).
