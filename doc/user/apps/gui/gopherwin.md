# Gopher window

## What it does

A Gopher browser in a window: menus and text pages, links you click or reach
with Tab, Back and Forward. The Start menu has it under Internet > Gopher.
For the terminal version, see [gopher](../shell/gopher.md).

```
gopherwin [URL]
```

It opens URL, or the home page: the setting `gopher.home` (shared with
`gopher`; default `gopher://gopher.floodgap.com/`). A URL may leave out the
`gopher://` part. A bad URL prints the reason and a usage line and exits 2;
so do two arguments. Without the window manager running it prints
`gopherwin: can't reach the window manager: ...` and exits 1.

Set another home page with [config](../shell/config.md):

```sh
config set gopher home gopher://sdf.org/
```

## How to use it

### The window

```
+------------------------------------------------------------+
| [Back] [Forward] [Home] [Reload] [gopher://host/1/dir    ] |
|------------------------------------------------------------|
| Welcome to my gopher hole                                  |
| [DIR] Software                                             |
| [TXT] About this server                                    |
|                                                            |
|------------------------------------------------------------|
| 3 items                                                    |
+------------------------------------------------------------+
```

- **Toolbar**: Back and Forward (greyed when there is nowhere to go), Home,
  and Reload, which reads **Stop** while a page is loading.
- **Address**: the URL of the page. Type another and press Enter to open it.
- **Page**: a menu shows each item as a small icon for its type and a link
  (the drawing above shows the icons as `[DIR]` and `[TXT]`); info lines are
  plain text. If an icon cannot be drawn, the type's label (`[DIR]`) shows in
  its place. The icons:

  | Icon | Item types |
  |---|---|
  | folder | `1` menu |
  | page with lines | `0` text |
  | magnifier | `7` search |
  | globe | `h` web link |
  | red disc with an X | `3` error |
  | page with `01` | `9`, `5`, `d` binary files |
  | framed picture | `g`, `I`, `p` pictures |
  | note | `s` sound |
  | monitor | `8`, `T` telnet |
  | person card | `2` CSO |
  | page with `?` | any other type |

  A text file shows as a code block,
  in a fixed-width font. Spaces are kept, so ASCII art lines up.
- **Status line**: `Loading HOST... N KB` while a page comes, then
  `N items` (a menu) or `N lines` (a text), or `Stopped`, or the error
  (`HOST: reason`).

The title is the URL without `gopher://`, then ` - Gopher`
(`127.0.0.1:5300/1/dir - Gopher`); before the first page it is `Gopher`.

The window stays responsive while a page loads: you can scroll, go Back or
press Stop.

### Links

Click a link, or move to it with Tab (Shift+Tab goes back) and press Enter.
What happens depends on the item type:

| Item | What it does |
|---|---|
| Menu (`1`), text (`0`) | Opens in the window. |
| Search (`7`) | A box asks for the search terms (its prompt is the item's text); OK opens the answer, a menu, as a page. A search URL that already has terms (from the address field, or Back) opens without asking. |
| Pictures (types `g`, `I`, `p`) | Open in the window as a page of their own, like a menu: Back returns. PNG, JPEG, GIF and BMP are shown in the card's 16 colors, dithered, fitted to the width of the view when opened (Reload fits it again after a resize). Limits: 1 MB file; 50 megapixels for JPEG and PNG, 1 megapixel for GIF and BMP (a JPEG or PNG is decoded straight to about the size shown); over 1 MB the status says `Image over 1 MB: use Save Page As`, and a file this viewer cannot read says `Can't show NAME: REASON`. To keep the file, use File > Save Page As. |
| Files (binary, sound) | The Save dialog asks where, starting in the folder of the last save and with the file's name. The file comes in the background (`Saving NAME... N KB`, then `Saved NAME (N KB)`); the page stays as it was. Stop cancels and removes the partial file. |
| Web link (`h`) | A `gemini://` address (`URL:gemini://...`) opens in the [Gemini window](gemini.md). Any other web address (`URL:` selectors) opens in the [Web browser](web.md). |
| Telnet (`8`, `T`) | A box asks `Telnet to HOST:PORT?` (with `(login: NAME)` when the item names one). Yes opens a [Terminal](term.md) running `telnet HOST PORT`. |
| Anything else (CSO, unknown types) | The status line says `Can't open [TYPE] items`. |

Typing a `gemini://` address in the address field opens the Gemini window too.

Only one fetch runs at a time: opening a page, or another download, while a
download is going stops the download and removes its file.

### Bookmarks

Below a separator the Bookmarks menu lists the first 30 bookmarks by name (the URL when a name
is empty; a long name is cut with `...`); with more, a last item **More...** opens Organize. At
most 100 bookmarks fit; adding one more says `100 bookmarks: delete some first`. A bookmark
whose URL does not parse shows `Bad bookmark: URL`. The menu is rebuilt after every change.

They live in `$HOME/.gopher-bookmarks` (`/sd/home/.gopher-bookmarks`), a text file, one line per
bookmark: the URL, a tab, the name and, optionally, another tab and a description. Lines that do not parse are kept in the file but never
shown. Without a usable `$HOME` the bookmark items are dim and `gopherwin` logs
`gopherwin: no HOME: bookmarks off`.

The first time (no `$HOME/.gopher-bookmarks` yet) the list is the twelve defaults from
`/sys/etc/gopher/bookmarks`, in the ROM: Floodgap, Veronica-2 search, news, weather, Hacker News,
phlogs, SDF and more, each with a description. `gopherwin` logs
`gopherwin: bookmarks: defaults from /sys/etc/gopher/bookmarks`. Loading writes nothing: the first
change (add, edit, delete, move) saves the whole list to `$HOME`, so a default you delete stays
deleted. To get the defaults back, delete `$HOME/.gopher-bookmarks`.

### Limits

- A page holds at most 1 MB; a longer one is cut there (the status line and
  the end of the page say `cut at 1 MB`).
- Back keeps up to 32 pages. Old pages are kept in memory up to 2 MB; past
  that the oldest are dropped and fetched again when you go Back to them.
- A server that sends nothing for 30 seconds, or doesn't connect within 10,
  gives `HOST: timed out`.

Each page also writes one line to the error output (the window manager's
log when started from the Start menu): `gopherwin: URL: N bytes`,
`gopherwin: URL: HOST: reason` or `gopherwin: URL: stopped`.

## Keys

| Item | Key | What it does |
|---|---|---|
| File > Open URL... | Ctrl+L | Puts the cursor in the address field, its text selected. |
| File > Save Page As... | Ctrl+S | Saves the page to a file chosen in the Save dialog (greyed on the empty start page). A menu or text is written as the server sent it, in UTF-8; a picture is written unchanged; a page you came back to with Back or Forward is fetched again to be saved. Named after the selector's last part, with `.gph` (menu) or `.txt` when it has no extension (a picture: its own name, or `image`). |
| File > Quit | Ctrl+Q | Closes the window. |
| Edit > Copy | Ctrl+C | Copies the selected text (of the page, or of the address field). |
| Edit > Select All | Ctrl+A | Selects the whole page (or the address). |
| Edit > Copy Page URL | | Copies the page's `gopher://` URL to the clipboard. |
| Edit > Find... | Ctrl+F | Searches the page text: Match case, Whole word, Up or Down, Wrap around. The match is selected and scrolled into view; a miss says `Not found: TEXT` on the status line. |
| Edit > Find Next | F3 | Repeats the last Find (opens the dialog when there was none). |
| View > Theme... | | Colors, font, margin and spacing of the page ([text themes](../../text-themes.md)). |
| Go > Back | Alt+Left | The page before; it comes back where you had scrolled. |
| Go > Forward | Alt+Right | The page you went Back from. |
| Go > Home | Alt+Home | Opens the home page. |
| Go > Reload | Ctrl+R | Fetches the page again, keeping the scroll position. |
| Go > Stop | Esc | Stops the page loading; the old page stays. |
| Bookmarks > Add Bookmark | Ctrl+D | Saves the page's URL under a name you edit in a box (greyed on the empty start page). The name starts as the text of the link that opened the page, else the URL without `gopher://`. |
| Bookmarks > Organize Bookmarks... | | The Organize dialog: Open, Edit..., Move Up, Move Down, Delete, Close. It shows the selected bookmark's URL and description under the list; Edit... changes the name and the description. |
| Bookmarks > (a name) | | Opens that bookmark. |
| Help > Gopher Help | | Starts `/sys/wm/help` on this page. |

Backspace on the page also goes Back. Up, Down, PgUp, PgDn, Space, Home and
End scroll; so do the mouse wheel and the scrollbar. Select text by dragging
with the mouse; right click offers Copy and Select All.
