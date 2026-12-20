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

- **Feeds** (left): the feed list; a feed with unread items shows their number, `LWN.net (5)`.
  The first feed is selected when the window opens. Selecting a feed that is not loaded fetches
  it; a loaded feed shows its items at once.
- **Items** (top right): a red dot marks an unread item; then the Date (local time, or the feed's own text when it could not be
  understood) and the Title, in the feed's order. Selecting an item shows it below and marks it
  read. Enter or a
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
| Feeds | Import OPML... | | reads an OPML file (the feed list other readers export; `*.opml`, `*.xml`, up to 1 MB) and adds every feed that is not in the list yet; it says how many it added and how many were already there. Folders in the file are flattened |
| Feeds | Export OPML... | | writes the whole list as an OPML 2.0 file (default name `feeds.opml`, title "Ace of Clubs feeds") |
| Feeds | Refresh | F5 | fetches the selected feed again; the old items stay until the new ones arrive |
| Feeds | Refresh All | Shift+F5 | fetches every feed in list order, one at a time (the status line says `Refreshing 2/4: NAME...`); a feed that fails keeps its old items and shows its error when selected |
| Feeds | Stop | Esc | stops the fetch |
| Feeds | Quit | Ctrl+Q | |
| Item | Open in Browser | Enter | opens the item's link with `/sys/wm/web` |
| Item | Copy Link | | puts the item's link on the clipboard |
| Item | Mark Unread | | marks the selected item unread |
| Item | Mark All Read | | marks every item of the selected feed read |
| Help | RSS Help | | this page |

A relative link inside an item is resolved against the item's own link. Only `http://` and
`https://` links open; a link to another scheme (or `mailto:`) says so in the status line.

## Files

`$HOME/.rss-feeds` holds the feed list, in the bookmarks format: one feed per line, its address,
a tab and its name. A missing file is created as a copy of the default feeds in
`/sys/etc/rss/feeds` (LWN.net, Hacker News, BBC News); edit the list with Add Feed and Organize
Feeds. Without `HOME` the window has no list (the status line says so) and Add Feed and
Organize Feeds are off.

`$HOME/.rss-read` remembers which items were read: one line for each, two 64-bit hashes in hex
(of the feed's address and of the item's id: its guid, else its link, else its title), at most
500 for a feed, the oldest dropped first. An item with none of those is always unread. The file
is written when the selected feed changes, after Refresh All and when the window closes.

Loaded feeds stay in memory while the window is open; there is no offline reading.

## OPML

Import adds only `http://` and `https://` feeds, with the title the file gives (or the address
when it has none). The list holds at most 100 feeds: the rest of a longer file is not imported,
and the message says how many. A file that is not OPML (the root is not `<opml>`) or is broken
XML is refused with the reason and the line. Exporting then importing the same file adds nothing.

## Errors

A feed that cannot be fetched keeps its row; selecting it shows the reason in the status line
(`HTTP 404`, `not a feed (root <html>)`, a connection error) and selecting it again tries
again. The same line goes to the log as `rss: ADDRESS: REASON`; a good fetch logs
`rss: GET ADDRESS: N items, N bytes, N ms`.

## Not yet

Pictures in the items are planned. The library behind the window is described in [Feed library](../../../developer/rss.md).
