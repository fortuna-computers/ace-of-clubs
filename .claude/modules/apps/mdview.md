# Markdown viewer (`/sys/wm/mdview`, task 9.11)

Shows one Markdown file in a window, read-only, on the Markdown view widget (`sdk/ui/ui_view.h`, 9.2.18). Opened by the file manager for `.md` files (9.9) or by hand; an Edit command hands the file to Notepad. C on `sdk/ui`. Not in the Start menu. What it does for users: `doc/user/apps/gui/mdview.md` (written by 9.11). Its sibling with navigation is Help ([help.md](help.md)).

## Code map

- `programs/wm/mdview/mdview.c`: the program: window, menu, load/reload/open, links, Edit (`MDV_EDITOR`).
- `programs/wm/mdview/mdview_link.c`: pure: classify a link (anchor, `.md` path, other); host test `test/test_mdview.c`.
- `rom.cmake`: `program_sources_mdview` = `ACE_UI_VIEW`.

## Decisions

- **2026-12-13, Markdown viewer (9.11).** (Andre.)
  - **Two programs, not one with modes**: the viewer shows one page and has no navigation (no history, no table of contents); Help (9.12) has the fixed navigation and never edits. They share only the library widget.
  - **The program**: `mdview [file]`; no file: the Open dialog (9.2.21, filter `Markdown|*.md`) first, Cancel exits 0. Title `name.md - Viewer`. The view fills the window. Menus File (Open Ctrl+O, Edit Ctrl+E, Reload F5, Close) and Help (runs `help user/apps/gui/mdview.md`).
  - **Links**: `#anchor` scrolls (`ui_view_scroll_to_anchor`); a relative link to a `.md` file (`#` part allowed) starts another `mdview` on it (resolved against the file's folder); anything else (a URL, another file type, a missing anchor's target file): message box "Can't open link: target".
  - **Edit**: starts the editor (a constant, `/sys/wm/notepad` for now; the IDE when it exists) on the file, not waited for; greyed for files under `/sys` (read-only). The user reloads with F5 after saving.
  - **Errors**: an unreadable file: error box naming the path and `strerror`, then the Open dialog (Cancel exits 1). No WM: `mdview: can't reach the window manager: ...`, exit 1. Usage errors exit 2.
  - **File manager**: its open table (files.md, "File manager (9.9)") maps `.md` to `mdview` instead of Notepad; whichever of 9.9c and 9.11 lands second makes the change.
  - Why: Andre wants a plain viewer opened from files, with editing handed to the editor.
