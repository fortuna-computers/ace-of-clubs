# Markdown view (`sdk/md4c/`, `sdk/ui/md/`)

Task 9.2.18: a Markdown widget for the UI library. 9.2.18a (done) is the document model; 9.2.18b is the layout (`plans/md-layout.md`), 9.2.18c the widget (`plans/md-view.md`). Plans carry the details until they are developed.

## Decisions (Andre, 2026-12-11; DECISIONS "Markdown view (9.2.18)")
- Parser: md4c 0.5.3 (MIT), vendored unchanged in `sdk/md4c/` (0.6.0 was out when vendored; the plan said 0.5.x). It compiles warning-free with the SDK's flags, so nothing builds with `-w`.
- Programs opt in with `ACE_UI_MD` (`sdk/ace.mk`, `sdk/ace-program.cmake`): md sources + md4c + `ACE_UI`.
- Dialect: GitHub flags plus `MD_FLAG_NOHTML` (raw HTML shown as text). GitHub's slug rule for heading anchors. No size cap (PSRAM; failure is `ENOMEM`). Images keep only their alt text.
- Model: a flat list of blocks, each with styled text runs (`ui_md_doc`), link targets, tables, headings with anchors. Pure C, host-tested.
- **Selection and copy (9.2.18d), 2026-12-14.** Mouse only (no caret): drag selects across styles, wrapped lines, blocks and tables (document order, so a table goes row by row, cell by cell); a press on a link that moves 4 px or more starts a selection instead, a release without moving still follows it; a still click clears; double-click selects a word (the text area's classes) and the drag then extends by words; Shift+click extends from the anchor; autoscroll every 50 ms past the top or bottom edge. Ctrl+C / Ctrl+Ins copy, Ctrl+A selects all. Copy is **plain text as shown**, not the Markdown source (Andre: like a browser; the model keeps no source offsets): one newline between tight list items and table rows, a blank line between other blocks; headings without `#`, rules skipped, no `> ` for quotes; markers `- `, `N. `, `[ ] `/`[x] ` (only when the selection includes the item's start), 2 spaces per extra list level; hard breaks `\n`; table cells joined by tabs; alt text `[alt]`. Over 64 KB: `EFBIG`, logged, nothing copied (no truncation). Look: `HIGHLIGHT_TEXT` on `HIGHLIGHT` over link and code colors; decorations and wrap gaps not highlighted. The selection is document offsets: it survives scroll, resize, font change and focus loss; `ui_md_set_text` clears it. Right-click: the shared edit menu (`ui__clip_menu`, Cut/Paste greyed); a `UI_CONTEXT` callback replaces it. No new public API (`ui_widget_edit` COPY/SELECT_ALL; CUT/PASTE give 0). mdview and Help get an Edit menu (Copy, Select All); mdview's File > Edit becomes "Open in Editor". Andre's choices; plans `md-select.md` (9.2.18d1), `md-select-view.md` (d2).

## Code map
- `sdk/md4c/`: upstream `md4c.c`, `md4c.h`, `LICENSE.md`, `README.ace` (version, how to update).
- `sdk/ui/md/md_internal.h`: private declarations (`ui_md_doc`, `ui__md_parse`, `ui__md_free`), one line per file at its top.
- `sdk/ui/md/md_doc.c`: md4c's callbacks into the model.
- `sdk/ui/test/test_ui_md_doc.c`: host test (`make test`).
- `sdk/ui/md/md_layout.c`: the layout (9.2.18b): blocks to positioned fragments (`ui_md_frag`), decorations (`ui_md_deco`: rules, quote bars, code boxes, table grid, task boxes) and link boxes (`ui_md_hit`); metrics are named constants at its top. Inline text goes pieces (runs + generated `[`/`]`) -> one cell per code point -> `flow()` (wrap) -> `finish_line()` (alignment, table cut, code backgrounds, hits).
- `sdk/ui/test/test_ui_md_layout.c`: host test (`make test`).
- `sdk/ui/ui_md.h` + `sdk/ui/md/ui_md.c` (9.2.18c): the widget (public API, `UI_LINK`). It keeps the doc, the layout, scroll, focused/pressed link and a child `ui_scroll`; the layout's own 4 px margin is the page margin (the widget adds only the bevel). Painting: decos, then frags from `ui__md_first_frag_at`, bold by overstrike, italic by two clipped draws; `has_glyph` answers from the font slot (0 and 4 have `◦ ▪`). `programs/tests/uidemo` ("markdown" window) and `uitest` (`test_md`) use it.
- `sdk/ui/md/md_select.c` (9.2.18d1): the selection model, pure: `ui__md_pos_at` (point to offset), `ui__md_word_at`, `ui__md_frag_sel` (selected bytes of a fragment), `ui__md_sel_text` (plain-text copy). A new list kind (bullet vs number) at a depth gets a blank line before it.
- `sdk/ui/test/test_ui_md_select.c`: host test (`make test`).
- `sdk/ui/test/test_ui_md.c`: host test with the fake backend (`make test`).
