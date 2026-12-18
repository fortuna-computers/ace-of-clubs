# Gopher window

A Gopher browser in a window: menus and text pages, links you click or reach
with Tab, Back and Forward. The Start menu has it under Internet > Gopher.
For the terminal version, see [gopher](../shell/gopher.md).

## Usage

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

## The window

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
- **Page**: a menu shows each item as its type label (`[DIR]`, `[TXT]`...)
  and a link; info lines are plain text. A text file shows as a code block,
  in a fixed-width font. Spaces are kept, so ASCII art lines up.
- **Status line**: `Loading HOST... N KB` while a page comes, then
  `N items` (a menu) or `N lines` (a text), or `Stopped`, or the error
  (`HOST: reason`).

The title is the URL without `gopher://`, then ` - Gopher`
(`127.0.0.1:5300/1/dir - Gopher`); before the first page it is `Gopher`.

The window stays responsive while a page loads: you can scroll, go Back or
press Stop.

## Links

Click a link, or move to it with Tab (Shift+Tab goes back) and press Enter.
Menus (`[DIR]`) and text files (`[TXT]`) open in the window. Other item
types (search, binary files, telnet, `h` links) are not supported yet: the
status line says `Not yet: [TYPE]`.

## Menus and keys

| Item | Key | What it does |
|---|---|---|
| File > Open URL... | Ctrl+L | Puts the cursor in the address field, its text selected. |
| File > Quit | Ctrl+Q | Closes the window. |
| Edit > Copy | Ctrl+C | Copies the selected text (of the page, or of the address field). |
| Edit > Select All | Ctrl+A | Selects the whole page (or the address). |
| Go > Back | Alt+Left | The page before; it comes back where you had scrolled. |
| Go > Forward | Alt+Right | The page you went Back from. |
| Go > Home | Alt+Home | Opens the home page. |
| Go > Reload | Ctrl+R | Fetches the page again, keeping the scroll position. |
| Go > Stop | Esc | Stops the page loading; the old page stays. |
| Help > Gopher Help | | Starts `/sys/wm/help` on this page. |

Backspace on the page also goes Back. Up, Down, PgUp, PgDn, Space, Home and
End scroll; so do the mouse wheel and the scrollbar. Select text by dragging
with the mouse; right click offers Copy and Select All.

## Limits

- A page holds at most 1 MB; a longer one is cut there (the status line and
  the end of the page say `cut at 1 MB`).
- Back keeps up to 32 pages. Old pages are kept in memory up to 2 MB; past
  that the oldest are dropped and fetched again when you go Back to them.
- A server that sends nothing for 30 seconds, or doesn't connect within 10,
  gives `HOST: timed out`.

Each page also writes one line to the error output (the window manager's
log when started from the Start menu): `gopherwin: URL: N bytes`,
`gopherwin: URL: HOST: reason` or `gopherwin: URL: stopped`.
