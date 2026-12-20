# Wikipedia window

Reads Wikipedia: search with suggestions as you type, the article in the document view, its
contents beside it, links, Back and Forward. The Start menu has it under Internet > Wikipedia.
It needs the network (Wi-Fi); the answers come from the MediaWiki API, as JSON.

## Usage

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

## The window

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
  View > Contents Pane hides it; the bar between the panes moves.
- **Article** (right): links open another article in the same window; `#section` links scroll;
  red links and pages outside the articles (File:, Category:, Special:, ...) say "Not followed" on
  the status line; any other link opens in the web browser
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
- **Wiki > Options**: the language at start, and the load mode and pictures (both shown greyed
  out: they come later). Saved in `[wiki]` as `lang`, `load` and `images`.
- **Status line**: what is loading, "No article named TITLE" when there is none, or an error.

Pictures show as their alternative text. The article is cleaned before it is shown: edit links,
reference marks and lists, navigation boxes, maintenance boxes and the sections that only list
sources (References, Notes, External links, Further reading, Bibliography, Sources, Citations;
in Portuguese Referências, Notas, Ligações externas, Bibliografia, Leitura adicional, Fontes)
are dropped, and a formula shows as its source text. The last five articles (1 MB in all) are
kept, so Back, Forward and opening a title seen lately are instant. A line on stderr times a
load: `wiki: TITLE fetch N ms (K KB) json N ms clean N ms (K KB -> K KB) layout N ms`, or
`wiki: TITLE cached (K KB) layout N ms`.

The request names the program in its `User-Agent` (`AceWiki/1.0`), as Wikimedia asks of API
clients.
