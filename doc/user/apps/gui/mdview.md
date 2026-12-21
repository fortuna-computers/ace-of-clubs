# Markdown viewer

## What it does

Shows one Markdown or HTML file in a window. It reads the file and never changes it.
The file manager opens `.md` files in it; a file ending in `.html` or `.htm` is shown as an
HTML page (see [HTML](../../../developer/gui/ui-view.md#html); no CSS, no script; sample pages are in `/sys/demos/html/`)
and its `<title>` is the window's title; a link to another `.md`, `.html` or `.htm` file opens
it in a new window; you can also start it by hand.

```
mdview [file]
```

With no file, the Open dialog asks for one (Cancel quits). A file that can't
be read gives an error box naming the file and the reason, then the Open
dialog; Cancel there quits with status 1. More than one argument prints a
usage line and exits 2. Without the window manager running it prints
`mdview: can't reach the window manager: ...` and exits 1.

The window's title is `name.md - Viewer`. The page fills the window and
follows its size. Up, Down, PgUp, PgDn, Space, Home and End scroll; so do the
mouse wheel and the scrollbar. A code block wider than the window has its own
bar: drag it, click it, or hold Shift and turn the wheel over the block. Tab moves the focus from link to link and Enter
follows the focused link. The page is drawn as described in
[the Markdown view](../../../developer/gui/ui-view.md) (headings, lists, task lists,
quotes, code, tables, links, bold, italic, strikethrough, images).

## How to use it

### Forms

Form fields in an HTML page are real controls: type in them, tick them, pick from the
drop-downs. Tab and Shift+Tab walk links and fields. The viewer sends nothing: Enter in a
text field, or a submit button, shows what would be sent in a line under the page
(`POST /login: user=ana&pw=...`; `(this page)` when the form has no action).
`/sys/demos/html/forms.html` has examples.

### Images

Pictures in the page (`![alt](file.png)`) are read from files, the path relative
to the page's folder (or absolute): PNG, JPEG, GIF, BMP and FVB. A picture shows in
the card's 16 colors, shrunk to fit the window's width (up to 480 px high). A file that
is missing, is over 4 MB or over the size limit of its format (50 megapixels for JPEG and PNG, 1 for the other formats), or a link such as `http://...` leaves `[alt]`
in its place (and mdview prints a line on its error output). Images inside table
cells always show `[alt]`.

### Links

- `#section`: scrolls to that heading (nothing happens if the page has none).
- A relative path to a `.md` file, with or without `#section`: opens it in
  another viewer window, resolved against the folder of the current file (the
  `#section` part is dropped).
- Anything else (`https://...`, `mailto:...`, another file type): a box says
  `Can't open link: <target>`.

## Keys

| Item | Key | What it does |
|---|---|---|
| File > Open... | Ctrl+O | Pick another file (filter `Markdown and HTML`, or all files); the dialog starts at the current file. |
| File > Open in Editor | Ctrl+E | Starts the editor (`/sys/wm/notepad`) on the file and goes on; the viewer doesn't wait. Greyed for a file under `/sys` (read-only). |
| File > Reload | F5 | Reads the file again and keeps the scroll position. Use it after saving in the editor. |
| File > Close | Ctrl+W | Closes the window. |
| Edit > Copy | Ctrl+C | Copies the selected text (plain text, as shown). |
| Edit > Select All | Ctrl+A | Selects the whole page. |
| View > Theme... | | Colors, font, margin and spacing of the page ([text themes](../../text-themes.md)). |
| Help > About the viewer | | Starts `/sys/wm/help` on this page. |

Select text by dragging with the mouse (double click selects a word, Shift+click
extends, dragging past the edge scrolls); right click offers Copy and Select All.

If the editor or Help isn't installed, a box says `Can't start <program>:
<reason>`.
