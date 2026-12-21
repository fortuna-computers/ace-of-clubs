# Help

## What it does

Shows this documentation in a window: a tree of pages on the left, the page on
the right. It reads `/sys/doc` (a copy of the `doc/` folder in the firmware)
and never changes anything. It is in the Start menu as **Help**.

```
help [page]
```

`page` is relative to `/sys/doc` and may end in `#anchor`
(`help user/apps/gui/term.md`). With no page, Contents (the documentation's
`README.md`) is shown. A page that can't be opened gives an error box
`Can't open page: <reason>`, then Contents. More than one argument prints a
usage line and exits 2. Without the window manager running it prints
`help: can't reach the window manager: ...` and exits 1. If `/sys/doc/README.md`
can't be read, an error box names the reason and the program exits 1.

The window's title is `Help - <page name>`.

## How to use it

### The tree and the page

The tree is the list in the documentation's `README.md`: **Contents** first,
then one node per link, the top level opened. Click a node, or move to it with
the arrow keys and press Enter, to show its page. The page takes the keys of the
[document view](../../../developer/gui/ui-view.md): Up, Down, PgUp, PgDn, Space,
Home, End, the wheel and the scrollbar scroll (a code block wider than the page
has its own bar, also moved by Shift+wheel); Tab moves the focus from link to
link and Enter follows it.

The pages show their pictures (the documentation's `.png` files, shrunk to the
window's width); a picture that can't be shown leaves its `[alt]` text.

### Links

- `#anchor` scrolls the page to that heading.
- A link to another `.md` page of the documentation shows it and selects its
  node in the tree (opening its branch). A page with no node leaves the tree
  with no selection, and its first heading names the window.
- Any other link (`https://...`, a file that isn't a `.md`, a page outside
  `/sys/doc`) gives a box `External link: <target>`; Help doesn't follow it.

## Keys

| Item | Key | What it does |
|---|---|---|
| File > Close | Ctrl+W | Closes the window. |
| Edit > Copy | Ctrl+C | Copies the selected text of the page. |
| Edit > Select All | Ctrl+A | Selects the whole page. |
| View > Show Tree | Ctrl+B | Shows or hides the tree (checked while shown). Hidden, the page takes the whole window. |
| View > Theme... | | Colors, font, margin and spacing of the page ([text themes](../../text-themes.md)). |
| Go > Back | Alt+Left | The previous page, at its scroll position. Greyed when there is none. |
| Go > Forward | Alt+Right | Undoes a Back. Greyed when there is none. |
| Go > Contents | Alt+Home | Shows Contents. |

Select text on the page by dragging with the mouse (double click selects a word,
Shift+click extends); right click offers Copy and Select All.

Back and Forward remember 32 pages. Showing a new page (a link, a tree node,
Contents, an `#anchor`) clears Forward.
