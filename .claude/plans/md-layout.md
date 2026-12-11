# Plan: 9.2.18b Markdown view, the layout (pure)

## Goal
Turn the document model of 9.2.18a (`ui_md_doc`, `sdk/ui/md/md_internal.h`) and a
width into positioned pieces: text fragments with a style, and decorations (rules,
boxes, bars, grid lines, check boxes), plus each heading's y and each link's boxes.
Pure C (no widget, no backend), host-tested. The widget that draws this is 9.2.18c
(`plans/md-view.md`). Needs 9.2.18a.

## Decisions (Andre, 2026-12-11; DECISIONS "Markdown view (9.2.18)")
- The card's fonts are monospace bitmaps (7x14 default): a character is one cell of
  width `cw`, whatever the style. Bold (overstrike) and italic (slant) don't change
  widths; there is no bigger font for headings.
- Headings: bold; H1 extra space above and a 2-px rule under it across the width;
  H2 a 1-px rule; H3-H6 bold only, H4-H6 dim.
- Inline code: a filled background behind the text. Code blocks: a filled box;
  long lines wrap at the character with no mark; tabs expand to 4 columns.
- Tables: each column gets its natural width (widest cell); if the table is wider
  than the space, columns shrink in proportion, never below 4 cells, and cells
  word-wrap; 1-px grid lines; header row bold; `:-:` alignment honored. If even 4
  cells a column don't fit, the table is laid out at that minimum and cut at the
  right edge (no horizontal scroll).
- Block quotes: a 3-px bar on the left per depth, text indented.
- Lists: bullets `•`, `◦`, `▪` by depth (deeper repeats the last), falling back to
  `*`, `-`, `+` when the font lacks the glyph; ordered `N.`; task items a small
  check box (drawn, not a glyph), checked or not.
- Images: `[alt]`, dim. Hard breaks respected.

## Design
`sdk/ui/md/md_layout.c`, declarations in `sdk/ui/md/md_internal.h`. Suggested
shapes (Claude may adjust; keep it data, not logic in the painter):

```c
typedef struct { int x, y; uint32_t off, len; uint8_t style; int16_t link; } ui_md_frag;
     // one line's piece of one run (or of a generated text: bullets, numbers, "[", "]",
     // which live in the layout's own small text buffer: flag it, e.g. UI_MD_GEN)
enum { UI_MD_D_RULE, UI_MD_D_BAR, UI_MD_D_BOX /*code bg*/, UI_MD_D_GRID, UI_MD_D_CHECK, UI_MD_D_CHECKED };
typedef struct { uint8_t kind; int x, y, w, h; } ui_md_deco;
typedef struct { int x, y, w, h; int link; } ui_md_hit;   // a link's box on one line
typedef struct {
    int width, height;                   // laid out for width; total height in px
    int cw, ch;                          // the font cell
    ui_md_frag *frags; int nfrags;       // in y order (then x)
    ui_md_deco *decos; int ndecos;       // drawn before the frags
    ui_md_hit  *hits;  int nhits;        // in document order: Tab order of links
    int *heading_y;                      // per doc heading: top y of its block
    int *block_y;                        // per doc block: top y (resize keeps the top block)
    char *gen; size_t gen_len, gen_cap;  // generated texts
} ui_md_layout;

int  ui__md_layout(ui_md_layout *l, const ui_md_doc *d, int width, int cw, int ch,
                   bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx);  // 0 or ENOMEM
void ui__md_layout_free(ui_md_layout *l);
int  ui__md_first_frag_at(const ui_md_layout *l, int y);   // binary search, for painting
int  ui__md_hit_at(const ui_md_layout *l, int x, int y);   // link index or -1
```

`has_glyph` lets 9.2.18c ask whether the font has a bullet (no such call exists
today: see Open). Widths count UTF-8 code points × `cw` (as `ui_text_width` does).

Metrics (pixels; constants at the top of `md_layout.c`, named): padding 4 around
the page; block gap `ch/2` (none between tight list items); H1 gap above `ch`,
rule 2 px with 2 px space; list indent per depth `2*cw` plus the marker column
(`2*cw` for bullets/check boxes, `(digits+2)*cw` for numbers, right-aligned digits
within one list); quote bar 3 px wide at the quote's left, text `cw` after it; code
box padding 4 px; table cell padding 4 px horizontally, 2 px vertically; inline-code
background 1 px wider than its text on each side (deco, behind). A paragraph wraps
at spaces; a word longer than the line breaks at the character; spaces at a wrap
are dropped. Alignment in table cells moves each line inside the cell.

## Steps
1. `md_layout.c` and its declarations; the generated-text buffer; wrapping helper
   that works across runs of different styles (a word can span runs: `**bo**ld`).
2. Blocks in order: paragraph, heading (+rule deco), code block (box deco, char
   wrap, tab expansion, an empty line still takes a line), rule (deco), list markers
   (frag or check-box deco on the item's first line), quote bars (one deco per
   depth spanning the block's height, merged across consecutive blocks of the same
   quote), tables (natural widths, shrink, wrapped cells, grid decos, header bold,
   alignment), `[alt]` for ALT runs.
3. Hits: one per line piece of a link (a link wrapped over two lines has two hits
   with the same index); inline code inside a link is still part of the hit.
4. `heading_y`, `block_y`, `height`.
5. Host tests `sdk/ui/test/test_ui_md_layout.c` in `kernel/Makefile`'s `test`
   target (links md4c, `md_doc.c`, `md_layout.c`). Build docs from Markdown with
   `ui__md_parse` so tests read naturally; a dump helper prints frags as
   `y x "text" style`.
6. Code map in `.claude/modules/apps/markdown.md`: add `md_layout.c` and the test.

## Tests (host; cw=7, ch=14 unless said)
- A paragraph narrower than the width: one line at (pad, pad). Exactly the width:
  one line. One character over: wraps at the last space; the space is dropped.
- A word longer than the line breaks at the character; a URL autolink likewise.
- Mixed styles on one line keep x positions contiguous (`a **b** c`: three frags at
  x, x+2cw, x+4cw); a word across runs (`**bo**ld`) is not broken between runs.
- Hard break starts a new line; soft break was a space (9.2.18a).
- Heading levels: H1 gets the gap and a 2-px rule deco, H2 1-px, H3 none; H4 style
  carries a dim flag (or the widget decides by level: pick one and test it).
- Code block: a 100-char line at width 300 wraps at the character into ⌈…⌉ lines;
  a tab at column 1 becomes 3 spaces; box deco covers all its lines plus padding.
- Lists: depth 1/2/3 indents; bullets fall back to `*`,`-`,`+` when `has_glyph`
  says no; numbers `9.` and `10.` right-aligned in one list; loose list has gaps,
  tight none; task boxes as decos; continuation paragraph aligned with the text.
- Quote: bar deco spans the quote's blocks; nested quote two bars.
- Tables: natural widths when they fit; shrink in proportion when not (check
  column widths); 4-cell minimum then cut; wrapped cell grows its row; right and
  center alignment; header frags bold; grid decos count = rows+1 + cols+1.
- Hits: a link in one line → one hit with its box; wrapped over two lines → two;
  `ui__md_hit_at` inside, on the edge, and between lines; link order = document order.
- `heading_y` increases; `ui__md_first_frag_at` for y before the first, inside,
  after the last.
- Width smaller than one cell + padding: lays out one character per line, no hang
  or crash. Width 0: EINVAL.
- Empty doc: height = 2*pad, no frags.
- ENOMEM path frees everything (if an allocation hook exists from 9.2.18a).

## Commit
Code, tests, the module file's map, and this plan deleted, in one commit;
`Decisions:`/`Open questions:` in the message.

## Open
- `has_glyph`: the library knows the built-in fonts' ranges only by table, if at
  all. 9.2.18c decides how to answer it (a small table of the built-in fonts' bullet
  support, or always fall back). Keep the callback so the layout stays pure.
