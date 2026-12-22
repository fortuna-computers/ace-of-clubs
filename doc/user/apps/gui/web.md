# Web browser

## What it does

Shows web pages in a window: HTML (headings, paragraphs, lists, tables, links, form fields),
plain text and Markdown, over `http` and `https`. There is no JavaScript and no CSS. Pictures
(GIF, JPEG, PNG, BMP) are fetched after the text is shown; one that can't be loaded stays as its alt text. Forms are sent, cookies are
kept, files are downloaded and words in the address field search the web. A reader view shows
a page as plain text, without its layout. Start it from the Start menu (**Internet**, **Web**).

```
web [URL]
```

`URL` is `http://` or `https://`; one with no scheme gets `https://` (`web example.org`). With no
URL the window opens on the home page (setting `[web] home`, default `about:blank`, an empty page
with the cursor in the address field). More than one argument prints a usage line and exits 2; an
address that can't be used (another scheme, such as `ftp://`) prints `web: can't open ...` and
exits 2. Without the window manager running it prints `web: can't reach the window manager: ...`
and exits 1.

## How to use it

### The window

A toolbar with **<** (Back), **>** (Forward), **Reload** (which becomes **Stop** while a page is
loading), **Home** and the address field; the page; a status line. The window's title is the
page's `<title>` followed by ` - Web`, or the address when it has none.

Type an address and press Enter to load it. Text with a space in it, or with no dot (and that is
not `host:port`), is not an address: it is searched for with the page in the `search` setting.
`example.org` and `localhost:8080` get `https://` added. The field shows the final address after redirects.
While a page loads the window stays alive: you can scroll the old page, type, or press Stop. The
status line shows what the load waits for (`Connecting to HOST...`, `TLS handshake...`, `Waiting for HOST...`, `Loading 120 KB (95 KB/s)`), then `Done: 120 KB in 1.8 s`, or `HTTP 404` for an error status
(the server's error page is shown), or what failed (the address can't be found, the connection was
refused, the certificate was bad, and so on; the page area then shows the same). A page over 4 MB
is cancelled with "page too large".

An address or link that is itself a picture (PNG, JPEG, GIF or BMP, by its type; with no type or
`application/octet-stream`, by a `.png`, `.jpg`, `.jpeg`, `.gif` or `.bmp` ending) is shown as a
page with that picture, titled with its file name, even with **Load Images** off. View Source has
nothing to show for it. The size limit is that of a page (4 MB).

Click a link or Tab to it and press Enter. Links with `#name` scroll to that heading on the same
page. A `gemini://` link or address opens the Gemini window, and a `gopher://` one the [Gopher window](gopherwin.md). Links to other schemes (`mailto:`, `ftp:`) say so in the status line and do nothing. Back and
Forward keep the last 50 pages and the scroll position of each. The last ten pages (1 MB in
all, a bigger page is not kept) are also kept in memory: Back and Forward show them at once, at
their scroll position, with `From memory` in the status line and no network use; the pictures
come from the picture cache. An older page, or one that was too big, is loaded again. Reload
always loads from the network and replaces the kept page. Reader views are not kept.

### Timing

For each page the window writes one line to its stderr (the log): `web: timing URL connect=Nms
tls=Nms first=Nms body=Nms (W KB wire, B KB) layout=Nms`. The wire size is what came over the
network (smaller than the page when the server sent it gzipped); layout is the time the document
view took to parse and lay the page out. It does that away from the window's own thread, so the
window keeps answering meanwhile; the line is written when the page appears.

### Pictures

The text comes first. Once the page is laid out, its pictures are fetched in page order, two at
a time, each shrunk to fit the window and dithered for the card's 256 colors. The status line
shows `Images 3/12` while they load, then `Images: 12 shown` (or `Images: 10 of 12 shown`). At
most 40 pictures per page and 1 MB per file are loaded; the rest, a file the viewer can't read
and a `data:` address stay as the alt text. Pictures are asked for only when they come within
two screens of the visible part, so scrolling down starts the fetching of the ones that come
near. SVG pictures (such as Wikipedia's header logos) are not supported and show their alt text.
Pictures are fetched without cookies.

Converted pictures are kept in memory (512 KB, the least recently used goes first), so loading
a page again does not fetch them again. Going to another page, Stop and Reload cancel the
pictures still loading. The log gets a second line per page: `web: images URL N ok, N failed, N
cached in Nms`.

**View > Load Images** turns pictures off (every one stays its alt text) or on; turning it on
loads the page again.

### Forms

Fields in a page work as they look: type in them, tick boxes, pick from lists. Enter in a text
field or a click on a submit button sends the form: a GET form puts the fields in the address
(replacing any query it had), a POST form sends them in the request body. The answer is a normal
page, with its own history entry. Back and Forward show a POST answer from memory while it is
kept; once it is not, and on Reload, the page is loaded again with GET, so nothing is sent twice. Forms that upload files (multipart) send nothing.

### Cookies

The browser keeps the cookies sites set, and sends them back, for the session. Those with an
expiry are saved in `/sd/etc/web/cookies.txt` (Netscape/curl format) after each page and when the
window closes, and read again at the next start. Cookies with no expiry end with the window. With
no SD card nothing is saved.

### Downloads

When a page's type is not HTML, plain text, Markdown or a picture web shows (a zip, a PDF) and the status is
not an error, a Save As dialog asks for the file, starting in `/sd` with the name from the address.
The file is then fetched again (so a form's POST is sent again) and written as it arrives, with no
size limit. The status line shows `Downloading ADDRESS... N KB` and then `Saved N KB to PATH`. The
page you were on stays. Stop (or loading another page) cancels the download and removes the partial
file. Cancel in the dialog downloads nothing.

### Bookmarks

The **Bookmarks** menu lists the saved pages (the first 30; **More...** opens the full list).
**Add Bookmark** (Ctrl+B) asks for a name, starting with the page's title, and saves the page's
address. **Organize Bookmarks...** opens the list to rename, move, delete or open entries. They
live in `~/.web-bookmarks`. Until the first change creates that file, the list is the system's
defaults from `/sys/etc/web/bookmarks`: 13 sites that are plain HTML and load fast (DuckDuckGo,
Wiby, 68k.news, Agência Brasil in Portuguese, CNN Lite, Legible News, LWN.net, Hacker News,
Lobsters, Wikipedia, Project Gutenberg, textfiles.com and the first website). Deleting a default
is kept: the first change saves the whole list to your file. At most 100. A bookmark to a `gopher://` or
`gemini://` address opens the matching window.

### Find

**Edit > Find...** (Ctrl+F) searches the page's text; **Find Next** (F3) goes on. The status line
says `Not found: TEXT` when there is no match.

### View Source

**File > View Source** writes the page as it came (after gzip, before layout) to
`/tmp/web-source-N.html` and opens it in [Notepad](notepad.md). The file is removed when the
Web window closes.

### Reader view

Some pages are too heavy for the Ace: tables of layout, menus, advertisements. The **Reader**
button (or Page > Reader View, Ctrl+R) asks a reader service for the page as Markdown, and shows
that instead. The status line says `Reader view (r.jina.ai)`, the button reads **Original** and
the address field keeps the page's own address. Press it again to load the original page. Links
in the reader view are resolved against the original page; following one leaves the reader view,
and so does Back, Forward and Home. Reload keeps it.

The service is a third party: it sees the address of the page, and the page is fetched by it, not
by the Ace (so pages that need your login or cookies are not read, and no cookies are sent). When
the service refuses (a rate limit, a blocked site), its own answer is shown. The reader view of
`about:blank` or of a page that is not `http`/`https` says `No page to read`.

### Settings

In the `[web]` section of the configuration (`config set web.home https://example.org`, see
[configuration](../../configuration.md)):

| Key | Default | Meaning |
|---|---|---|
| `home` | `about:blank` | The page opened with no argument and by the Home button. |
| `reader` | `https://r.jina.ai/` | The reader service: the page's address is added at the end of this text, and the answer is read as Markdown. |
| `images` | `yes` | `no` loads no pictures (the same as View > Load Images off). |
| `search` | `https://html.duckduckgo.com/html/?q=%s` | Where words typed in the address field go: `%s` is replaced by the words, with spaces as `+` and other characters as `%XX`. Without `%s` the words are added at the end. |

The page is drawn by the [document view](../../../developer/gui/ui-view.md), which lists the HTML
elements it understands.

## Keys

| Item | Key | What it does |
|---|---|---|
| Page > Open Location... | Ctrl+L | Puts the cursor in the address field, with the address selected. |
| Page > Reload | F5 | Loads the page again and keeps the scroll position (not a history entry). |
| Page > Stop | Esc | Cancels the load in progress. |
| View > Load Images | | Shows or hides the pictures of pages (see Pictures). |
| Page > Reader View | Ctrl+R | Switches the page to its reader view and back (see below). |
| File > View Source | | Opens the page's HTML in Notepad. |
| Page > Quit | Ctrl+Q | Closes the window. |
| View > Theme... | | Colors, font, margin and spacing of the page ([text themes](../../text-themes.md)). |
| Go > Back | Alt+Left | The previous page. |
| Go > Forward | Alt+Right | The next page. |
| Go > Home | Alt+Home | The home page. |
| Edit > Copy | Ctrl+C | Copies the selected text. |
| Edit > Select All | Ctrl+A | Selects the whole page. |
| Edit > Find... / Find Next | Ctrl+F / F3 | Searches the page. |
| Bookmarks > Add Bookmark | Ctrl+B | Saves the page's address. |
| Bookmarks > Organize Bookmarks... | | Edits the list. |
