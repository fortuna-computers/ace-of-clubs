# Gemini window

A browser for [Gemini](https://geminiprotocol.net/), the small text protocol: pages in
`text/gemini` ("gemtext"), links you click or reach with Tab, Back and Forward. The Start menu
has it under Internet > Gemini. The library behind it is described in
[Gemini library](../../../developer/gemini.md).

## Usage

```
gemini [URL]
```

It opens URL, or the home page: the setting `gemini.home` (default
`gemini://geminiprotocol.net/`). A URL may leave out the `gemini://` part. A bad URL prints the
reason and a usage line and exits 2; so do two arguments. Without the window manager running it
prints `gemini: can't reach the window manager: ...` and exits 1.

```sh
config set gemini home gemini://example.org/
```

## The window

```
+------------------------------------------------------------+
| [Back] [Forward] [Home] [Reload] [gemini://host/path     ] |
|------------------------------------------------------------|
| # A heading                                                |
| Some text                                                  |
| Another page                                               |
|                                                            |
|------------------------------------------------------------|
| 3 lines, 1 link                                            |
+------------------------------------------------------------+
```

- **Toolbar**: Back and Forward (greyed when there is nowhere to go), Home, and Reload, which
  reads **Stop** while a page is loading.
- **Address**: the URL of the page. Type another and press Enter to open it. A `gopher://`
  address opens [Gopher](gopher.md); an `http://` or `https://` one opens the web browser when
  there is one, else it is copied to the clipboard.
- **Page**: gemtext turned into the look of the Markdown view. Headings (`#`, `##`, `###`),
  list items, quotes, preformatted blocks (a fixed-width font, spaces kept; the alt text is not
  shown), and one line of text per paragraph. A blank line is a blank paragraph. Each link
  line is a link, shown with its text (the address when it has none). A link to another
  scheme shows it after the text, as `Web (https)`. Text that is not valid UTF-8 is read as
  Latin-1. Other `text/*` pages (`text/plain`...) show as one code block.
- **Status line**: `Loading HOST... N KB` while a page comes, then `N lines, N links`, or the
  error (`HOST: reason`), `Stopped`, or the server's answer (`51 Not found`).

The title is `Gemini - ` and the URL of the page; before the first page it is `Gemini`.
The window stays responsive while a page loads: you can scroll, go Back or press Stop.

## Links and status codes

Click a link, or move to it with Tab (Shift+Tab goes back) and press Enter.

| Link | What it does |
|---|---|
| `gemini://`, or relative | Opens in the window. |
| `gopher://` | Starts `/sys/wm/gopherwin` on it. |
| `http://`, `https://` | Starts `/sys/wm/web` on it when that program exists; else copies the URL (`Copied: URL (no web browser)`). |
| Anything else (`mailto:`...) | Copies the URL (`Copied: URL`). |

What the server answers decides what the window does:

| Status | What happens |
|---|---|
| 10 | A box asks for the text the server wants (its prompt is the server's message); OK fetches the same URL with the answer as its query. Cancel leaves the page as it was. |
| 11 | The same, with the text hidden (a password). |
| 20 | `text/gemini` and other `text/*` are shown. Any other type says `Not yet: TYPE` (saving and pictures come later). |
| 30, 31 | Followed, up to 5 times in a row, to `gemini://` addresses only; the history holds the final address. Another scheme, or more than 5, gives a page that says so. |
| 40-59 | A page with the code and its meaning, the server's message and the URL. It is in the history like any page; Reload asks again. |
| 60-69 | The same, saying that client certificates are not supported. |

A page that is over 1 MB is cut there (`cut at 1 MB` on the status line). Only one fetch runs
at a time.

## Certificates

Gemini servers mostly use certificates they signed themselves, so nothing can be checked
against a list of authorities. The window uses trust on first use, as `ssh` does: the first time
it reaches a server it stores the certificate's SHA-256 fingerprint in `~/.gemini-known-hosts`
(one line per `host:port`), and later visits must show the same certificate. A certificate
that replaces one that had expired is taken, with a line on stderr
(`gemini: HOST:PORT: certificate replaced an expired one`). A **different** certificate is
refused: the page says `Certificate changed` and nothing is fetched (a dialog to accept it
comes in a later version). Without `$HOME` the store is not saved: the window says so on stderr.

## Menus and keys

| Item | Key | What it does |
|---|---|---|
| File > Open Location... | Ctrl+L | Puts the cursor in the address field, its text selected. |
| File > Quit | Ctrl+Q | Closes the window. |
| Edit > Copy | Ctrl+C | Copies the selected text (of the page, or of the address field). |
| Edit > Select All | Ctrl+A | Selects the whole page (or the address). |
| Edit > Copy Page URL | | Copies the page's URL to the clipboard. |
| Go > Back | Alt+Left | The page before; it comes back where you had scrolled. |
| Go > Forward | Alt+Right | The page you went Back from. |
| Go > Home | Alt+Home | Opens the home page. |
| Go > Reload | Ctrl+R | Fetches the page again, keeping the scroll position. |
| Go > Stop | Esc | Stops the page loading; the old page stays. |
| Help > Gemini Help | | Starts `/sys/wm/help` on this page. |

Backspace on the page also goes Back. The history keeps 50 pages each way (the oldest pages
lose their text first when they add up to over 2 MB, and are fetched again). Up, Down, PgUp,
PgDn, Space, Home and End scroll; so do the mouse wheel and the scrollbar.

## Limits

- No client certificates (status 6x), no IPv6 addresses, no `userinfo` in URLs.
- Pictures, saving files, Find and Page Info are not in this version.
- Emoji draw as the font's missing glyph.
