# Web browser

Shows web pages in a window: HTML (headings, paragraphs, lists, tables, links, form fields),
plain text and Markdown, over `http` and `https`. There is no JavaScript and no CSS, and
images show as their alt text, so pages that need them look bare. Form submission, cookies,
downloads and the reader view are not there yet.

## Usage

```
web [URL]
```

`URL` is `http://` or `https://`; one with no scheme gets `https://` (`web example.org`). With no
URL the window opens on the home page (setting `[web] home`, default `about:blank`, an empty page
with the cursor in the address field). More than one argument prints a usage line and exits 2; an
address that can't be used (another scheme, such as `ftp://`) prints `web: can't open ...` and
exits 2. Without the window manager running it prints `web: can't reach the window manager: ...`
and exits 1.

## The window

A toolbar with **<** (Back), **>** (Forward), **Reload** (which becomes **Stop** while a page is
loading), **Home** and the address field; the page; a status line. The window's title is the
page's `<title>` followed by ` - Web`, or the address when it has none.

Type an address and press Enter to load it. The field shows the final address after redirects.
While a page loads the window stays alive: you can scroll the old page, type, or press Stop. The
status line shows `Loading ADDRESS... N KB`, then `Done`, or `HTTP 404` for an error status
(the server's error page is shown), or what failed (the address can't be found, the connection was
refused, the certificate was bad, and so on; the page area then shows the same). A page over 4 MB
is cancelled with "page too large". A type that web can't show (an image, an archive) gives a
note saying so.

Click a link or Tab to it and press Enter. Links with `#name` scroll to that heading on the same
page. Links to other schemes (`mailto:`, `ftp:`) say so in the status line and do nothing. Back and
Forward keep the last 50 pages and the scroll position of each.

## Menus and keys

| Item | Key | What it does |
|---|---|---|
| Page > Open Location... | Ctrl+L | Puts the cursor in the address field, with the address selected. |
| Page > Reload | F5 | Loads the page again and keeps the scroll position (not a history entry). |
| Page > Stop | Esc | Cancels the load in progress. |
| Page > Quit | Ctrl+Q | Closes the window. |
| Go > Back | Alt+Left | The previous page. |
| Go > Forward | Alt+Right | The next page. |
| Go > Home | Alt+Home | The home page. |
| Edit > Copy | Ctrl+C | Copies the selected text. |
| Edit > Select All | Ctrl+A | Selects the whole page. |

## Settings

In the `[web]` section of the configuration (`config set web.home https://example.org`, see
[configuration](../../configuration.md)):

| Key | Default | Meaning |
|---|---|---|
| `home` | `about:blank` | The page opened with no argument and by the Home button. |

The page is drawn by the [Markdown view](../../../developer/gui/ui-md.md), which lists the HTML
elements it understands.
