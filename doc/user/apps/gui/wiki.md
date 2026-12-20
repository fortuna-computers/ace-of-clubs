# Wikipedia window

Reads Wikipedia: search with suggestions as you type, the article in the document view, its
contents beside it, links, Back and Forward. The Start menu has it under Internet > Wikipedia.
It needs the network (Wi-Fi); the answers come from the MediaWiki API, as JSON.

## Usage

```
wiki [TITLE]
```

Opens the article TITLE (words after `wiki` are joined with spaces; redirects are followed), or
starts empty with a hint. The language is the setting `wiki.lang`, `en` (default) or `pt`.
An option starting with `-` prints `usage: wiki [TITLE]` and exits 2; without the window manager
running it prints `wiki: can't reach the window manager: ...` and exits 1.

```sh
config set wiki lang pt
```

## The window

```
+------------------------------------------------------------+
| [Back] [Forward] [Search...                              ] |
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
- **Article menu**: Back, Forward, Find (Ctrl+F, F3 for the next), Copy Link (the page's address
  on wikipedia.org), Open in Web Browser, Quit. Edit has Copy and Select All.
- **Status line**: what is loading, "No article named TITLE" when there is none, or an error.

Pictures show as their alternative text. The whole article is shown as the API gives it
(references, navigation boxes and all), so a long one such as "Brazil" takes several seconds to
fetch and lay out: a line on stderr, `wiki: TITLE fetch N ms (K KB) json N ms layout N ms`, times
it.

The request names the program in its `User-Agent` (`AceWiki/1.0`), as Wikimedia asks of API
clients.
