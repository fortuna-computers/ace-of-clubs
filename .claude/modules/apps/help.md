# Help (`/sys/wm/help`, task 9.12)

Browses the user documentation (`doc/`, copied to `/sys/doc/` in the firmware) in a window: a tree on the left built from `/sys/doc/README.md`'s nested list of links, the page on the right in the Markdown view widget (`sdk/ui/ui_view.h`, 9.2.18). Read-only. C on `sdk/ui`. In the Start menu (`Help = /sys/wm/help`). Built in three tasks: 9.12a docs in the ROM, 9.12b the tree parser (pure, host-tested), 9.12c the program. What it does for users: `doc/user/apps/gui/help.md` (written by 9.12c).

## Code map

Filled by 9.12b and 9.12c (file -> one-line purpose).

- `programs/wm/help/help.c`: the program: window, tree, page view, history (two 32-entry arrays), links, menu (View: Show Tree; Go: Back/Forward/Contents).
- `programs/wm/help/help_tree.h`, `help_tree.c`: parses `doc/README.md`'s first list of links into a `help_node` tree (md4c; pure C).
- `programs/wm/help/test/test_help_tree.c`: host test on small texts and on the real README (every page must exist under `doc/`).

## Decisions

- **2026-12-16, Show Tree (Ctrl+B).** (Andre asked for a way to maximize the text.) A checked View menu item hides the tree and gives the page the whole window (the tree is hidden with `ui_widget_show`, not destroyed, so the selection and history survive); focus moves to the page when hiding. Shown at start; the choice isn't remembered between runs. Page: `doc/user/apps/gui/help.md`.
- **2026-12-13, Help (9.12).** (Andre.)
  - **Its own program**, separate from the viewer (mdview.md, "Markdown viewer (9.11)"): fixed navigation, no editing, no search (search is a later task).
  - **The tree is `doc/README.md`'s list**, parsed at run time with md4c (vendored by 9.2.18a): each list item is a node named after its link's text, pointing to the link's page; nested lists are its children. An item with several links (the `sh, init, config, ...` rows) gives one leaf per link, at that item's level. A first node "Contents" shows the README itself. So the tree follows the docs with no second index to keep in sync.
  - **Layout**: tree a fixed 1/3 of the window on the left, the page the rest (no splitter widget exists). Title `Help - <link text>` (`Help - Contents` on the README).
  - **Navigation**: a tree node (click, Enter) shows its page. A link in a page: `#anchor` scrolls; a relative `.md` link resolving under `/sys/doc` shows that page (and its `#` part) and selects its tree node with `ui_tree_show` (no node: selection cleared); anything else: message box "External link: target". Back and Forward (Alt+Left / Alt+Right, menu Go) keep the page and its scroll position; a new visit drops the Forward list.
  - **Usage**: `help [page]`, `page` relative to `/sys/doc` (`help user/apps/gui/term.md`; a `#anchor` allowed), so other apps' Help menus can open their page. A missing page: error box, then the README.
  - Why: Andre wants Help to mirror `doc/README.md`'s tree, read-only, beside the page.
