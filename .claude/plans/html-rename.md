# Plan: 17.3a, rename the Markdown view to the document view (`ui_md` -> `ui_doc`)

## Goal
A mechanical rename, so HTML (17.3b-f) lands in a format-neutral widget. No behavior
change: every test passes before and after with only names changed.

## Decisions
markdown.md "HTML widget (17.3)". What the code needs beyond it:
- Public: `ui_md.h` -> `ui_doc.h`; every `ui_md_*` function -> `ui_doc_*`, except
  `ui_md_set_text` -> **`ui_doc_set_markdown`** (same signature). `ui_md_image_req` ->
  `ui_doc_image_req`. Comments of `UI_LINK`/`UI_IMAGE` in `sdk/ui/ui.h` say "document view
  (ui_doc.h)".
- Build switch `ACE_UI_MD` -> `ACE_UI_DOC` (`sdk/ace.mk`, `sdk/ace-program.cmake`), still
  pulling md4c and `ACE_IMAGE`.
- Folder `sdk/ui/md/` -> `sdk/ui/doc/`, with `git mv` so history follows:
  `md_internal.h` -> `doc_internal.h`, `md_doc.c` -> `doc_markdown.c` (it is the Markdown
  builder; 17.3d1 adds `doc_html.c` beside it), `md_layout.c` -> `doc_layout.c`,
  `md_select.c` -> `doc_select.c`, `ui_md.c` -> `ui_doc.c`, `ui_md_files.c` -> `ui_doc_files.c`.
  `sdk/md4c/` stays.
- Private names: `ui_md_doc` -> `ui_doc_model`, other `ui_md_*` types -> `ui_doc_*`,
  `ui__md_*` -> `ui__doc_*` (`ui__md_parse` -> `ui__doc_parse_markdown`), `UI_MD_*` ->
  `UI_DOC_*`. Static names inside files may stay.
- Host tests `sdk/ui/test/test_ui_md*.c` -> `test_ui_doc*.c` (`test/host.mk` blocks too).
- No compatibility wrappers or `#define`s for the old names.

## Steps
1. `git mv` the files above; rename the symbols (`sed` over `sdk/ui`, `programs`, `test`,
   then read the diff). Callers today: `programs/wm/mdview/mdview.c`,
   `programs/wm/help/help.c`, `programs/wm/gopherwin/gopherwin.c` and
   `test/test_gopher_md.c`, `programs/wm/ide/ide_tabs.c`, `programs/tests/uitest/uitest.c`,
   `programs/tests/uidemo/uidemo.c` (`grep -rn "ui_md\|ACE_UI_MD" programs sdk test` must
   end empty; md4c's own `MD_*` names are not ours, leave them).
2. `doc/`: `doc/developer/gui/ui-md.md` -> `ui-doc.md` ("Document view"), and every link to
   it (`grep -rln "ui-md\|ui_md\|ACE_UI_MD" doc`: README.md, developer/libs.md,
   gui/README.md, gui/ui.md, gui/ui-widgets.md). The page still describes Markdown only.
3. `.claude/`: `git mv .claude/modules/apps/markdown.md document.md`, title "Document view
   (`sdk/md4c/`, `sdk/ui/doc/`)", Code map paths updated; `design.md`'s module index row;
   the paths in `modules/apps/ui.md`, `mdview.md`, `help.md`, `gopher.md`, COVERAGE and
   OPEN_QUESTIONS (path mentions only; old commit messages and DECISIONS_ARCHIVE stay).
   DECISIONS.md entries keep their wording (they record history).
4. `make test-all` in `kernel/` (stale objects named md broke a test after 48b938a: clean the
   host build first), `make` (firmware), `make examples-test` if a doc example names it.

## Tests
- Host: all existing tests, renamed, pass.
- Board: `mdview help gopher ui` `.t` files (whichever exist: `ls test/board`), since four
  programs are rebuilt. No new tests.

## Open
Nothing.
