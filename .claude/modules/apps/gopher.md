# Gopher (`sdk/gopher/`, `/sys/wm/gopherwin`, task 17.1)

The Gopher library shared by the terminal client `gopher` (8.10, `programs/sh/gopher/`) and the GUI browser `gopherwin` (17.1, `programs/wm/gopherwin/`). Behavior: `doc/developer/gopher.md` (the library), `doc/user/apps/shell/gopher.md` and `doc/user/apps/gui/gopher.md` (the programs). The terminal client's own decisions stay in `modules/kernel/networking.md` (8.10).

## Code map

(Written by 17.1a and extended by each 17.1 subtask.)

- `sdk/gopher/` (the library, recipe `ACE_GOPHER` in `sdk/ace.mk` and `sdk/ace-program.cmake`; API in `doc/developer/gopher.md`): `gopher_url.[ch]` URLs, `gopher_menu.[ch]` parsing and item types, `gopher_hist.[ch]` history, `gopher_net.[ch]` the fetch and the memory sink. Host test `sdk/gopher/test/test_gopher_lib.c` (128 checks).
- `programs/sh/gopher/` (the terminal client): `gopher.c` (arguments, `-p`), `gopher_ui.[ch]` (the browser loop), `gopher_view.[ch]` (menu and text views), `gopher_term.[ch]` (terminal I/O), `gopher_text.[ch]` (display helpers: chars, clip, tail, wrap, find; pure). Host test `programs/sh/gopher/test/test_gopher.c` (22 checks, `gopher_text.c`). Board test `test/board/gopher.t`.
- `programs/wm/gopherwin/` (the GUI browser, `/sys/wm/gopherwin`; 17.1b, 17.1d): `gopherwin.c` (window, toolbar, menus, the history moves `show`/`go`/`fetch`/`restore_entry`, the message-pipe callback `on_msg`, the log lines; Backspace through `root_proc`), `gopher_job.[ch]` (the fetch worker: one thread per fetch, 16 KB stack, a message pipe to the UI, a cancel pipe as `gopher_fetch`'s `cancel_fd`; no UI calls), `gopher_md.[ch]` turns a parsed page into Markdown for `ui_md` (pure; `gmd_utf8` Latin-1, `gmd_menu`, `gmd_text`). Host tests `test/test_gopher_md.c` (runs the output through `sdk/ui/md/md_doc.c`), `test/test_gopher_job.c` (loopback server thread). Board test `test/board/gopherwin.t`. `rom.cmake`: `program_sources_gopherwin = ACE_UI_MD ACE_GOPHER` (duplicates removed), stack 32 KB (peak not measured: the debug link was garbled; COVERAGE "Gopher window"). Start menu `[Internet]` > Gopher (`programs/etc/start.menu`).

## Decisions

- **2026-12-17, Gopher GUI (17.1).** Andre's choices:
  - **Shared library.** URLs, menu parsing, item types, history and the fetch move from `programs/sh/gopher/` to `sdk/gopher/` (recipe `ACE_GOPHER`, like `ACE_HTTP`); both programs link it. The terminal-only display helpers (columns, clip, wrap, find) stay in the terminal client. Why: one tested copy, no program reaching into another's folder.
  - **Pages through `ui_md`.** Each page is converted to Markdown and shown in the Markdown view: a menu item is a type label and a link, info lines are text, a text file is a code block. Runs of spaces become non-breaking spaces (U+00A0) so ASCII art keeps its columns (checked on the board 2026-12-17 with `mdview`: columns line up, U+00A0 draws as a blank, escapes show plain; plain-space runs also survived in `ui_md`, but U+00A0 stays so the columns don't depend on that). Bytes that are not valid UTF-8 are read as Latin-1. Why: links, Tab between links, selection, Copy and scrolling come free; no new widget.
  - **Find in page** through a new `ui_md_find` (the find decision in `markdown.md`) and the standard Find dialog.
  - **Navigation:** Back and Forward (two `gopher_hist` stacks); the home page (config `gopher.home`, shared with the terminal client) or the URL argument opens at start.
  - **Fetch off the UI thread:** a worker thread runs `gopher_fetch`; it tells the UI through a pipe watched by `ui_watch_fd`; Stop writes to the pipe given as `gopher_fetch`'s `cancel_fd`. The widget library stays on one thread. Why: the window keeps repainting and Stop works during a slow fetch.
  - **Items:** search (7) asks in an input box; binaries are saved through the Save dialog with progress on the status line; `h` URLs are shown and copyable (opened by the web browser once 17.5 exists); telnet (8, T) opens `term telnet HOST PORT`.
  - **Bookmarks** in a menu, kept in a file under `$HOME` (17.1f), with the shared list and Organize dialog (ui.md "Bookmarks list and Organize dialog (17.2e)").
  - **Images** are shown once the image support (17.6) exists (17.1g); before that they are saved like binaries. Why: images in Markdown and HTML need the same decoder and view, so 17.6 comes first as its own task.
  - **Name** `gopherwin` (`gopher` is the terminal client, first on the PATH); Start menu group `[Internet]`.
- **2026-12-17, Gopher images (17.1g).** Andre's choices:
  - **In place:** an image item (types `g`, `I`, and `p`, which some servers use for PNG) opens as a page of its own, a one-image Markdown page, in the history like any page; Back returns. Why: no new process or temp files; the Markdown view's images (17.6c) already do the work. Rejected: handing it to `imgview` (9.26), thumbnails inline in menus (many fetches, the view's 192 KB budget).
  - **The type test stays in `gopherwin`**; `sdk/gopher` and the terminal client are unchanged (they keep saving images as binaries).
  - **Fetched like a page** (1 MB cap, `GOPHER_ITEM_MAX`); converted with `img_convert` on the UI thread when the view asks (`UI_IMAGE`), from the bytes already fetched. History entries of image pages keep no content (`page = NULL`): Back fetches again.
  - **A resize clips** (as 17.6c); Reload refits. **Save Page As** saves the original file; a click no longer opens the Save dialog for images.
