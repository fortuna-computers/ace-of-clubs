# Wikipedia window

## What it does

Reads Wikipedia: search with suggestions as you type, the article in the document view, its
contents beside it, links, Back and Forward. The Start menu has it under Internet > Wikipedia.
It needs the network (Wi-Fi); the answers come from the MediaWiki API, as JSON.

```
wiki [TITLE]
```

Opens the article TITLE (words after `wiki` are joined with spaces; redirects are followed), or
starts empty with a hint. The language at start is the setting `wiki.lang`, `en` (default) or `pt`
(Wiki > Options sets it).
An option starting with `-` prints `usage: wiki [TITLE]` and exits 2; without the window manager
running it prints `wiki: can't reach the window manager: ...` and exits 1.

```sh
config set wiki lang pt
```

## How to use it

### The window

```
+------------------------------------------------------------+
| [Back] [Forward] [Search...             ] [Random] [English] |
|------------------------------------------------------------|
| Contents         | Mars bar                                |
|  History         | The Mars bar is a chocolate-covered...  |
|  Sizes           |                                         |
|------------------------------------------------------------|
| Mars bar                                                   |
+------------------------------------------------------------+
```

- **Search box**: after a pause of a third of a second (two characters or more) the list on the
  left shows suggested titles. Down moves into the list, Enter or a double click opens one.
  Enter in the box opens what you typed as a title (the first letter may be lower case). Esc
  closes the suggestions and brings the contents back.
- **Contents** (left): the article's headings, indented by level; a click scrolls to one.
  View > Contents Pane hides it; View > Images turns pictures off or on; View > Theme... sets the colors, font, margin and spacing of the article ([text themes](../../text-themes.md)); the bar between the panes moves.
- **Article** (right): links open another article in the same window; `#section` links scroll;
  a picture's link (its File: page, with the picture at full size, author and license) opens in
  the web browser; red links and the other pages outside the articles (Category:, Special:, ...)
  say "Not followed" on the status line and are drawn in the theme's inactive link color
  (`link_off`, [text themes](../../text-themes.md)); any other link opens in the web browser
  when `/sys/wm/web` exists, else the status line says no browser is installed.
- **Back and Forward**: the buttons, Alt+Left / Alt+Right, Backspace (outside the search box). An
  article comes back where you left it. A new article after Back drops the forward part.
- **Esc** while an article loads stops it.
- **Tabs** (up to 8): each has its own language, history and scroll. Ctrl+T (Article > New Tab)
  opens an empty tab and puts the cursor in the search box; Ctrl+W (Close Tab) closes the
  shown one, and closing the last tab closes the window; Ctrl+Tab and Ctrl+Shift+Tab (Next
  Tab, Previous Tab) walk them, wrapping around. A strip with the article titles shows when
  there are two tabs or more (an x on a tab, or a middle click, closes it). Ctrl+click or a
  middle click on an article link opens it in a new tab next to the shown one, and it loads
  in the background without switching; Article > Open Selection in New Tab does the same for
  the selected suggestion or contents entry. A new tab starts in the language chosen last.
  A ninth tab is refused ("At most 8 tabs"). The article cache is shared: a tab whose article
  was dropped from it (to make room) loads it again when you switch to it, showing
  "Loading...", and comes back at the same scroll.
- **Article menu**: Back, Forward, Find (Ctrl+F, F3 for the next), Copy Link (the page's address
  on wikipedia.org), Open in Web Browser, Quit. Edit has Copy and Select All.
- **Random** (the toolbar button, Article > Random, Ctrl+R): opens a random article.
- **Results page**: Enter on text that is not an article's title shows a search of the whole
  wiki: a link and a snippet for each of up to 20 hits ("No results" when empty). It joins
  the history like an article.
- **Language**: View > English / Portuguese, or the toolbar button (it shows the current
  language and switches to the other), opens the same article in the other language through its
  language link, as a new history entry. It is greyed out when the article has no such version;
  with no article open (or a results page) it only changes the language of the next search.
- **Wiki > Options**: the language at start, how articles load (whole, or section by section) and
  whether pictures are shown. Saved in `[wiki]` as `lang`, `load` and `images`;
  the load mode applies to the next article opened.
- **Section by section** (`load = sections`): a long article opens with only its lead. The
  contents list shows every section from the start; each level-2 section is a heading with a
  "Load section" link until it is loaded. A section loads when you click its entry in the contents,
  follow its link (or a `#section` link into it), or scroll to within one window height of its
  heading (the check runs four times a second and only looks at sections below the top of the
  window, so the page never moves under you). One section loads at a time, with its subsections;
  Esc stops it, and a section that failed or was stopped loads only from its link. Find searches
  what is loaded: when it finds nothing and sections are missing, the status line says how many.
  The loaded parts stay in the article cache with the rest of the article. References, External
  links and the other source-list sections are left out, as in the whole mode.
- **Pictures** (`images = 1`, the default; View > Images turns them off or on for the session,
  Options saves it): a picture downloads when it comes within a window height of the visible part,
  two at a time, at most 40 per article (the rest stay as their alternative text). Of the sizes
  Wikipedia offers for a picture (its `srcset`), the widest that is at most 600 pixels wide is
  taken; a picture is never enlarged, and it is dithered to the card's 16 colors. The window has
  192 KB of the card's memory for pictures: once it is full, the later ones show as their
  alternative text. Pictures in tables (the infobox) are never fetched. The last 512 KB of
  converted pictures are kept, so Back, Forward and other tabs show them without a download. A
  picture that fails (an HTTP error, over 1 MB, a format the image library does not read) shows
  its alternative text and writes `wiki: image URL: REASON` on stderr; when the last picture of a
  page is in, stderr gets `wiki: images N in N ms`.
- **Articles too big to open whole**: when a whole article is over 4 MB, or does not fit in memory
  to be read, `wiki` loads it again section by section, once, and says so on the status line
  (`"TITLE" is too big to open whole: loading it section by section`). The option stays as it
  was. An answer that is not JSON shows "the answer is not JSON (byte N of M)".
- **Status line**: what is loading, "No article named TITLE" when there is none, or an error.

The article is cleaned before it is shown: edit links,
reference marks and lists, navigation boxes, maintenance boxes and the sections that only list
sources (References, Notes, External links, Further reading, Bibliography, Sources, Citations;
in Portuguese Referências, Notas, Ligações externas, Bibliografia, Leitura adicional, Fontes)
are dropped, and a formula shows as its source text. The last five articles (1 MB in all) are
kept, so Back, Forward and opening a title seen lately are instant. A line on stderr times a
load: `wiki: TITLE fetch N ms (K KB) json N ms clean N ms (K KB -> K KB) layout N ms`, or
`wiki: TITLE cached (K KB) layout N ms`, written when the page appears (layout, the time the
view took to parse and lay the page out, runs away from the window's thread: the window keeps
answering meanwhile; the JSON parse and the clean-up do not). In section mode the first line covers the outline and the
lead, and each section adds `wiki: TITLE section N "HEADING" fetch N ms (K KB -> K KB)`.

The request names the program in its `User-Agent` (`AceWiki/1.0`), as Wikimedia asks of API
clients.
