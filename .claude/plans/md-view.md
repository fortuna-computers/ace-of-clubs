# Plan: 9.2.18c Markdown view, the widget

## Goal
The public Markdown view widget: `sdk/ui/ui_md.h`, sources in `sdk/ui/md/`. It
parses a text (9.2.18a), lays it out (9.2.18b) and draws it in a scrollable,
read-only area with links usable by mouse and keyboard. For the viewer app (9.11)
and the help navigator (9.12). Needs 9.2.18a and 9.2.18b.

## Decisions (Andre, 2026-12-11; DECISIONS "Markdown view (9.2.18)")
1. **API** (programs opt in with `ACE_UI_MD`, like `ACE_UI_TERM`):

```c
// sdk/ui/ui_md.h
#include "ui.h"
// flags: none yet (0; others EINVAL).
ui_widget *ui_md_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags);
// Copies md (len bytes, need not end in NUL), parses and lays it out; scrolls to the top.
int ui_md_set_text(ui_widget *w, const char *md, size_t len);
// Table of contents: the headings in document order. Pointers stay valid until
// the next ui_md_set_text or the widget's destruction.
int ui_md_heading_count(ui_widget *w);
int ui_md_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor);
// Scroll so the heading with this anchor (GitHub slug) is at the top; -1/ENOENT if none.
int ui_md_scroll_to_anchor(ui_widget *w, const char *anchor);
// Scroll position in pixels, for Back/Forward; set clamps to the content.
int ui_md_scroll(ui_widget *w);
int ui_md_set_scroll(ui_widget *w, int y);
```
   New event in `ui.h`'s enum, at the end (after `UI_TERM_BELL`):
   `UI_LINK, // Markdown view (ui_md.h): a link was followed (arg: const char *, the target as written)`.
   The widget does **no navigation itself**: `#anchor` links are emitted too, so the
   app decides (in-page jump via `ui_md_scroll_to_anchor`, open a file, nothing),
   and in-page jumps can enter the app's Back history.
2. **Look** (layout in 9.2.18b; colors from the theme, no new theme keys): page
   `FIELD` background, `FIELD_TEXT` text, sunken bevel around it like the text area;
   links `HIGHLIGHT` + 1-px underline; code backgrounds `FACE`; dim text (H4-H6,
   `[alt]`) `TEXT_DISABLED`; rules, grid lines, quote bars, check boxes `EDGE`.
   - **Bold**: overstrike: draw the text, then again 1 px to the right.
   - **Italic**: the upper half of each glyph slanted right: draw the text twice
     under `ui_draw_clip`: the top `ch/2` rows at x+1, the bottom rows at x.
     Bold italic: both (4 draws). Clip back to the paint rectangle after.
   - Strikethrough: a 1-px line at `ch/2` across the fragment.
3. **Interaction**: mouse wheel, the vertical scrollbar (a child `ui_scroll`, shown
   only when the content is taller than the view, as `ui_area.c` does), and with
   focus Up/Down (one line, `ch`), PgUp/PgDn/Space (a page), Home/End.
   Links: a click (press and release on the same link) emits `UI_LINK`. The widget
   is one Tab stop; inside it, Tab moves a focus box to the next link (scrolling it
   into view), Shift+Tab to the previous one; Tab past the last link (or Shift+Tab
   before the first) is not handled, so focus leaves the widget. Enter on a focused
   link emits `UI_LINK`; with no focused link Enter is not handled (the default
   button gets it). No hover effect.
4. No text selection or copy (task 9.2.18d, later).

## Design
- `sdk/ui/md/ui_md.c`: the widget (proc, state, API). State: the doc, the layout,
  scroll y, focused link (-1), the pressed link (-1), the scrollbar child, the text
  copy (freed after parsing if the doc keeps its own copies; Claude's pick).
- Created with `ui__text_widget_new`/`ui_widget_new` as `ui_area.c` does, flag
  `UI_FOCUSABLE`; `UI_MSG_TAB_STOP` default. Errors at the API boundary through
  `ui__fail` (names the function, errno set), like the other widgets; a non-md
  widget passed in → EINVAL.
- Painting (`UI_MSG_PAINT`): bevel and background, then decos and frags whose
  y-range meets the paint rectangle (`ui__md_first_frag_at`), offset by -scroll.
  The focus box: `ui_draw_focus` around each hit of the focused link.
- Relayout on `UI_MSG_RESIZE` (width minus bevel and scrollbar when shown: lay out
  once; if the result needs the bar and the bar wasn't counted, lay out again with
  it) and on a font change (`ui_widget_set_font`: catch it the way auto-sized
  widgets refit; cell size from `ui__font_cell`). On relayout keep the first
  visible block at the top (`block_y`). `UI_MSG_THEME`: repaint only.
- `has_glyph` for 9.2.18b: answer from a small table of which built-in fonts have
  `•`, `◦`, `▪` (look at `~/prj/fortuna-graphics-card/data/fonts/*.txt`; fortuna 7x14
  has `•` and `○`, not `◦`; check each); unknown slot → false (fallback ASCII).
  If the fonts lack `◦`/`▪`, using `○`/`■` instead is fine: note it in the commit.
- `ui_md_set_text` on failure (ENOMEM, EINVAL from md4c) keeps the previous
  content and returns -1 with errno; it logs through `ui__fail`.
- Build: `ACE_UI_MD` exists since 9.2.18a; `kernel/main/rom.cmake`:
  `set(program_sources_uidemo ${ACE_UI_MD})` and the same for `uitest` (they still
  get `ACE_UI` through it). Touch `rom.cmake` for the new glob.

## Steps
1. `UI_LINK` in `ui.h`; `sdk/ui/ui_md.h`; `sdk/ui/md/ui_md.c`.
2. Painting with the styles; scrollbar; keys; mouse; links and Tab.
3. Host tests `sdk/ui/test/test_ui_md.c` with the fake backend
   (`sdk/ui/test/fake_backend.c`), in `kernel/Makefile` like `test_ui_term`
   (its own line: it links md4c and `sdk/ui/md/*.c`).
4. `uidemo`: a "Markdown" window (resizable, ~420x330) showing a built-in sample
   page with every feature (all heading levels, lists to depth 3, task list, quote,
   code block with a long line and a tab, table wider than the window, inline styles,
   an image, raw HTML, links: one `#anchor` the demo follows with
   `ui_md_scroll_to_anchor`, one external shown in a label under the view).
5. `uitest`: `test_md()` against the real WM: set text, heading count and anchors,
   `scroll_to_anchor` changes `ui_md_scroll`, `set_scroll` clamps, no batch refused
   while drawing every style. `test/board/ui.t`'s count line keeps matching.
6. Code map in `.claude/modules/apps/markdown.md`: `ui_md.h`, `ui_md.c`, the test;
   a line in `.claude/modules/apps/ui.md`'s map pointing to it.

## Tests (host, fake backend)
- Creation: bad flags EINVAL; a non-md widget to every `ui_md_*` → EINVAL.
- `set_text` then `heading_count`/`heading` (level, text, anchor); out-of-range i
  → EINVAL; pointers change after a second `set_text`; failure keeps old content.
- Paint commands (from the fake backend's log): a bold fragment draws twice at x
  and x+1; italic draws two clipped texts (top half at x+1); bold italic four;
  strikethrough a line; a link underlined in `HIGHLIGHT`; nothing drawn outside the
  paint rectangle's y-range (frags far below are skipped).
- Scroll: content shorter than the view hides the bar and `set_scroll(100)` clamps
  to 0; taller shows it; wheel, Up/Down, PgDn, Home/End move by the stated amounts
  and clamp; the scrollbar's `UI_CHANGED` scrolls the view.
- `scroll_to_anchor`: existing anchor puts its heading at the top (clamped at the
  end); unknown → -1/ENOENT, scroll unchanged.
- Links: press and release on a link → one `UI_LINK` with the target; press on a
  link, release elsewhere → none; press off, release on → none. `#x` targets are
  emitted, not followed.
- Keyboard links: Tab focuses link 0 and scrolls it into view; Tab again link 1;
  Tab after the last returns "not handled" (focus moves to the next widget in a
  window with two widgets); Shift+Tab mirrors; Enter emits `UI_LINK` for the focused
  link; Enter with none is not handled. A wrapped link gets a focus box per piece.
- Resize narrower: relayout, the first visible block stays at the top; the bar
  appears when the content no longer fits.
- Theme change repaints; font change relays out with the new cell.

## Commit
Code, tests, `uidemo`/`uitest`, the module file's map, and this plan deleted, in
one commit; `Decisions:`/`Open questions:` in the message. Board: `BOARD_TEST_ARGS="ui"`.

## Open (provisional; to OPEN_QUESTIONS)
- Entering the widget with Shift+Tab focuses no link (Shift+Tab again leaves): no
  direction is known on focus-in.
- Italic by half-slant is checked by eye by Andre in `uidemo`; a real italic font
  uploaded to a card slot could replace it later.
- No Lua binding (9.2.14 covers the standard widgets; a `ui.markdown` can come later if wanted).
