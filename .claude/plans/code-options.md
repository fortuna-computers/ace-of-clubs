# Plan: 9.5d Code editor options at run time (`ui_code_set_options`)

## Goal
Let a program switch the code editor's line numbers, auto-indent, bracket matching and
folding on and off on a live widget, for the IDE's Settings (9.5e5). One layer (the
`ui_code` widget), one tested commit. Effort S. **Needs 9.2.19a2 and 9.2.19d developed**
(read `sdk/ui/ui_code.h` and `sdk/ui/code/`; the plans `code-widget.md`, `code-fold.md` say
what they were meant to be).

## Decisions
See `modules/apps/code-editor.md`, Decisions, "Code editor options (9.5d) planned". What the
code needs:

```c
// ui_code.h, next to UI_CODE_NO_LINE_NUMBERS (0x01, a creation flag since 9.2.19a2):
#define UI_CODE_NO_AUTO_INDENT 0x02   // Enter doesn't copy the line above's indentation
#define UI_CODE_NO_BRACKETS    0x04   // no bracket-match boxes
#define UI_CODE_NO_FOLDING     0x08   // no fold boxes; all folds opened
// Replace the option flags (the same bits ui_code_new takes). -1 EINVAL on unknown bits.
int ui_code_set_options(ui_widget *w, unsigned flags);
unsigned ui_code_options(ui_widget *w);
```
- `ui_code_new` accepts the new bits too.
- Line numbers on/off: the gutter width changes (the fold boxes stay in the gutter if folding
  is on), the view relayouts, the cursor stays visible.
- Folding off: unfold all, no boxes, the fold keys (Ctrl+Shift+[ / ], vi `zc zo za zM zR`) do
  nothing; `ui_code_fold`/`_fold_all` return -1 ENOTSUP. Turning it back on finds the regions
  again (all open).
- Brackets off: no boxes, no scan.

## Steps
1. Find where `UI_CODE_NO_LINE_NUMBERS` is read in `sdk/ui/code/` (gutter width) and where
   auto-indent, bracket scan and fold boxes happen; gate each on the stored flags.
2. `ui_code_set_options`/`ui_code_options` in `ui_code.c`: validate, store, relayout,
   invalidate.
3. Host tests in `sdk/ui/test/test_ui_code.c`: each flag at creation and at run time; gutter
   width with/without numbers and folding; Enter without auto-indent; no bracket box drawn
   (the fake backend's draw log); folding off opens a folded region and `ui_code_fold` → -1
   ENOTSUP, back on works; unknown bit → EINVAL.
4. Docs (same commit): the code editor's section of `doc/developer/gui/ui-widgets.md` (or its
   own page, wherever 9.2.19 put it): the options. `code-editor.md` Code map: nothing new
   unless a file is added. Delete this plan; mark 9.5d done in `TASKS.md`.
