# RSS Reader

A reader for news feeds (RSS, RDF and Atom) in a window: your feeds on the left, the items of
the selected feed at the top right, and the selected item below it. The Start menu has it under
Internet > RSS Reader.

## Usage

```
rss
```

It takes no arguments: a bad one prints `usage: rss` and exits 2. Without the window manager it
prints `rss: can't reach the window manager: ...` and exits 1.

## The window

```
+------------+-------------------------------------------+
| Feeds      | Date              Title                   |
|            |-------------------------------------------|
| LWN.net    | 2026-12-19 14:05  A kernel release        |
| Test feed  | 2026-12-19 09:30  Another article         |
|            |===========================================|
|            | A kernel release                          |
|            | 2026-12-19 14:05 - Author                 |
|            | -------------------------------------     |
|            | The text of the item...                   |
+------------+-------------------------------------------+
| 20 items, 34 KB, 1.4 s                                  |
+---------------------------------------------------------+
```

- **Feeds** (left): the feed list. The first feed is selected when the window opens. Selecting a
  feed that is not loaded fetches it; a loaded feed shows its items at once.
- **Items** (top right): the Date (local time, or the feed's own text when it could not be
  understood) and the Title, in the feed's order. Selecting an item shows it below. Enter or a
  double click opens the item's link in the [web browser](web.md).
- **Item** (bottom right): the title (a link to the item's page), the date and author, then the
  item's text as HTML: paragraphs, lists, links, tables. Pictures are not loaded yet and show
  their alternative text. Clicking a link opens it in the web browser.
- The two bars between the panes can be dragged.
- The status line shows `Fetching NAME... 34 KB` while a feed loads, then the number of
  items, the size and the time. It also says when the feed stopped parsing early
  (`parse stopped: line 12: ...`; the items before it are kept), when its character set was not
  converted, and when it had more than 200 items (only the first 200 are kept).

## Menus and keys

| Menu | Item | Key | Does |
|---|---|---|---|
| Feeds | Add Feed... | | asks for an address, fetches it and adds the feed to the list when it is a feed |
| Feeds | Organize Feeds... | | rename, move and delete feeds (the same dialog as the bookmarks of other windows) |
| Feeds | Refresh | F5 | fetches the selected feed again; the old items stay until the new ones arrive |
| Feeds | Stop | Esc | stops the fetch |
| Feeds | Quit | Ctrl+Q | |
| Item | Open in Browser | Enter | opens the item's link with `/sys/wm/web` |
| Item | Copy Link | | puts the item's link on the clipboard |
| Help | RSS Help | | this page |

A relative link inside an item is resolved against the item's own link. Only `http://` and
`https://` links open; a link to another scheme (or `mailto:`) says so in the status line.

## Files

`$HOME/.rss-feeds` holds the feed list, in the bookmarks format: one feed per line, its address,
a tab and its name. A missing file is an empty list; Add Feed creates it. Without `HOME` the
window has no list (the status line says so) and Add Feed and Organize Feeds are off.

Loaded feeds stay in memory while the window is open; nothing else is saved, and there is no
offline reading.

## Errors

A feed that cannot be fetched keeps its row; selecting it shows the reason in the status line
(`HTTP 404`, `not a feed (root <html>)`, a connection error) and selecting it again tries
again. The same line goes to the log as `rss: ADDRESS: REASON`; a good fetch logs
`rss: GET ADDRESS: N items, N bytes, N ms`.

## Not yet

Read and unread marks, default feeds, Refresh All, OPML import and export, and pictures in the
items are planned. The library behind the window is described in [Feed library](../../../developer/rss.md).
