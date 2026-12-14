# Markdown view (`sdk/md4c/`, `sdk/ui/md/`)

Task 9.2.18: a Markdown widget for the UI library. 9.2.18a (done) is the document model; 9.2.18b is the layout (`plans/md-layout.md`), 9.2.18c the widget (`plans/md-view.md`). Plans carry the details until they are developed.

## Decisions (Andre, 2026-12-11; DECISIONS "Markdown view (9.2.18)")
- Parser: md4c 0.5.3 (MIT), vendored unchanged in `sdk/md4c/` (0.6.0 was out when vendored; the plan said 0.5.x). It compiles warning-free with the SDK's flags, so nothing builds with `-w`.
- Programs opt in with `ACE_UI_MD` (`sdk/ace.mk`, `sdk/ace-program.cmake`): md sources + md4c + `ACE_UI`.
- Dialect: GitHub flags plus `MD_FLAG_NOHTML` (raw HTML shown as text). GitHub's slug rule for heading anchors. No size cap (PSRAM; failure is `ENOMEM`). Images keep only their alt text.
- Model: a flat list of blocks, each with styled text runs (`ui_md_doc`), link targets, tables, headings with anchors. Pure C, host-tested.

## Code map
- `sdk/md4c/`: upstream `md4c.c`, `md4c.h`, `LICENSE.md`, `README.ace` (version, how to update).
- `sdk/ui/md/md_internal.h`: private declarations (`ui_md_doc`, `ui__md_parse`, `ui__md_free`), one line per file at its top.
- `sdk/ui/md/md_doc.c`: md4c's callbacks into the model.
- `sdk/ui/test/test_ui_md_doc.c`: host test (`make test`).
- `sdk/ui/md/md_layout.c`: the layout (9.2.18b): blocks to positioned fragments (`ui_md_frag`), decorations (`ui_md_deco`: rules, quote bars, code boxes, table grid, task boxes) and link boxes (`ui_md_hit`); metrics are named constants at its top. Inline text goes pieces (runs + generated `[`/`]`) -> one cell per code point -> `flow()` (wrap) -> `finish_line()` (alignment, table cut, code backgrounds, hits).
- `sdk/ui/test/test_ui_md_layout.c`: host test (`make test`).
- `sdk/ui/ui_md.h` + `sdk/ui/md/ui_md.c` (9.2.18c): the widget (public API, `UI_LINK`). It keeps the doc, the layout, scroll, focused/pressed link and a child `ui_scroll`; the layout's own 4 px margin is the page margin (the widget adds only the bevel). Painting: decos, then frags from `ui__md_first_frag_at`, bold by overstrike, italic by two clipped draws; `has_glyph` answers from the font slot (0 and 4 have `◦ ▪`). `programs/tests/uidemo` ("markdown" window) and `uitest` (`test_md`) use it.
- `sdk/ui/test/test_ui_md.c`: host test with the fake backend (`make test`).
