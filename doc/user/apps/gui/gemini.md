# Gemini window

## What it does

A browser for [Gemini](https://geminiprotocol.net/), the small text protocol: pages in
`text/gemini` ("gemtext"), links you click or reach with Tab, Back and Forward. The Start menu
has it under Internet > Gemini. The library behind it is described in
[Gemini library](../../../developer/lib-gemini.md).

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

## How to use it

### The window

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
  address opens [Gopher](gopherwin.md); an `http://` or `https://` one opens the web browser when
  there is one, else it is copied to the clipboard.
- **Page**: gemtext turned into the look of the document view. Headings (`#`, `##`, `###`),
  list items, quotes, preformatted blocks (a fixed-width font, spaces kept; the alt text is not
  shown), and one line of text per paragraph. A blank line is a blank paragraph. Each link
  line is a link, shown with its text (the address when it has none). A link to another
  scheme shows it after the text, as `Web (https)`. Text that is not valid UTF-8 is read as
  Latin-1. Other `text/*` pages (`text/plain`...) show as one code block.
- **Status line**: `Loading HOST... N KB` while a page comes, then `N lines, N links`, or the
  error (`HOST: reason`), `Stopped`, or the server's answer (`51 Not found`).

The title is `Gemini - ` and the URL of the page; before the first page it is `Gemini`.
The window stays responsive while a page loads: you can scroll, go Back or press Stop.

### Links and status codes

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
| 20 | `text/gemini` and other `text/*` are shown. `image/*` is shown in place, as a picture (see below). Any other type opens the Save dialog, with the last part of the address as the name. |
| 30, 31 | Followed, up to 5 times in a row, to `gemini://` addresses only; the history holds the final address. Another scheme, or more than 5, gives a page that says so. |
| 40-59 | A page with the code and its meaning, the server's message and the URL. It is in the history like any page; Reload asks again. |
| 60-69 | The same, saying that client certificates are not supported. |

A page that is over 1 MB is cut there (`cut at 1 MB` on the status line). Only one fetch runs
at a time.

### Certificates

Gemini servers mostly use certificates they signed themselves, so nothing can be checked
against a list of authorities. The window uses trust on first use, as `ssh` does: the first time
it reaches a server it stores the certificate's SHA-256 fingerprint in `~/.gemini-known-hosts`
(one line per `host:port`), and later visits must show the same certificate. A certificate
that replaces one that had expired is taken, with a line on stderr
(`gemini: HOST:PORT: certificate replaced an expired one`). A **different** certificate is
refused, and a box asks: "The certificate of HOST:PORT changed. The old one expires DATE.
Trust the new one?" **Yes** stores the new fingerprint and fetches the page again (once).
**No** (the default) shows a page that says `Certificate changed`; Reload asks again. Saving a
file never asks: it says the certificate changed, and you open the page to decide.
Without `$HOME` the store is not saved: the window says so on stderr.

**Page > Page Info...** (Ctrl+I) shows what the window knows of the page's fetch: the URL, the
status and meta line, the TLS version and cipher, the certificate's subject, its SHA-256
fingerprint (groups of four hex digits) and the trust state: `first seen (saved now)`, `known`,
`changed, accepted`, `replaced an expired one`, or `changed, not trusted (page not loaded)`.
A page that comes back from the history shows the values of its own fetch.

### Pictures and saving

An `image/*` answer opens as a page of one picture, scaled to fit the window (GIF, JPEG, PNG
and the other formats [Image Viewer](imgview.md) reads); the status line gives the size before
and after. Over 1 MB there is no picture (`Image over 1 MB: use Save Page As`).

**File > Save Page As...** (Ctrl+S) opens the Save dialog, starting in the folder of the last
save, with the last part of the address as the name (`.gmi` or `.txt` is added to a text page
without a dot in its name). The file gets the bytes as they came. A page shown again from
the history (or one cut at 1 MB) is fetched again into the file, with `Saving NAME... N KB`
on the status line; Stop cancels it and removes the file. A redirect is followed as for a page.

**Edit > Find...** (Ctrl+F) and **Find Next** (F3) search the page text.

### Bookmarks

They live in `$HOME/.gemini-bookmarks` (`/sd/home/.gemini-bookmarks`), a text file, one line per
bookmark. Without a usable `$HOME` the bookmark items are dim and `gemini` logs
`gemini: no HOME: bookmarks off`.

The first time (no `$HOME/.gemini-bookmarks` yet) the list is the ten defaults from
`/sys/etc/gemini/bookmarks`, in the ROM: the protocol's home, the Kennedy search engine, CAPCOM,
Station, the Geminispace BBS, Midnight Pub, Gemipedia, NewsWaffle, Cosmic Voyage and Ploum's
gemlog, each with a description. `gemini` logs `gemini: bookmarks: defaults from
/sys/etc/gemini/bookmarks`. Loading writes nothing: the first Add, delete or edit in Organize
saves the whole list to `$HOME`, and from then on the defaults are not read again, so a default
you deleted stays deleted. To get the defaults back, delete `$HOME/.gemini-bookmarks`.

A link to a Gemini page in the [Gopher window](gopherwin.md) (an `h` item, or an address typed in its
field) opens in this window.

### Limits

- No client certificates (status 6x), no IPv6 addresses, no `userinfo` in URLs.
- Pictures show one per page (an `image/*` answer); a gemtext link to a picture opens it as a page.
- Emoji draw as the font's missing glyph.

## Keys

| Item | Key | What it does |
|---|---|---|
| File > Open Location... | Ctrl+L | Puts the cursor in the address field, its text selected. |
| File > Save Page As... | Ctrl+S | Saves the page (see above). |
| File > Quit | Ctrl+Q | Closes the window. |
| Edit > Copy | Ctrl+C | Copies the selected text (of the page, or of the address field). |
| Edit > Select All | Ctrl+A | Selects the whole page (or the address). |
| Edit > Copy Page URL | | Copies the page's URL to the clipboard. |
| Edit > Find... | Ctrl+F | Searches the page. |
| Edit > Find Next | F3 | Searches again. |
| View > Theme... | | Colors, font, margin and spacing of the page ([text themes](../../text-themes.md)). |
| Go > Back | Alt+Left | The page before; it comes back where you had scrolled. |
| Go > Forward | Alt+Right | The page you went Back from. |
| Go > Home | Alt+Home | Opens the home page. |
| Go > Reload | Ctrl+R | Fetches the page again, keeping the scroll position. |
| Go > Stop | Esc | Stops the page loading; the old page stays. |
| Bookmarks > Add Bookmark | Ctrl+D | Saves the page's URL under a name you edit in a box (greyed on the empty start page). The name starts as the page's first heading, else the URL without `gemini://`. |
| Bookmarks > Organize Bookmarks... | | Opens the list to edit, reorder or delete bookmarks, or open one. |
| Bookmarks > (a name) | | Opens that bookmark. The menu lists the first 30; "More..." opens Organize. |
| Page > Page Info... | Ctrl+I | Certificate and fetch details (see Certificates). |
| Help > Gemini Help | | Starts `/sys/wm/help` on this page. |

Backspace on the page also goes Back. The history keeps 50 pages each way (the oldest pages
lose their text first when they add up to over 2 MB, and are fetched again). Up, Down, PgUp,
PgDn, Space, Home and End scroll; so do the mouse wheel and the scrollbar.
