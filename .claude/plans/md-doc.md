# Plan: 9.2.18a Markdown view, the document model (md4c + our blocks and runs)

## Goal
Vendor md4c and turn a Markdown text into our own document model: a flat list of
blocks, each holding styled text runs, plus the link targets and the headings with
their anchors. Pure C (no widget, no backend, no drawing), host-tested. Layout is
9.2.18b (`plans/md-layout.md`), the widget is 9.2.18c (`plans/md-view.md`).

## Decisions (Andre, 2026-12-11; DECISIONS "Markdown view (9.2.18)")
1. Parser: **md4c**, vendored unchanged (MIT; one `.c` and one `.h`; SAX-style
   callbacks, no tree allocated). New dependency, approved.
2. Layout of the code, like the terminal widget: `sdk/md4c/` (upstream),
   `sdk/ui/ui_md.h` (public API, 9.2.18c), sources in `sdk/ui/md/`, programs opt in
   with `ACE_UI_MD` (md sources + md4c + `ACE_UI`), so other ui programs don't
   compile md4c.
3. Dialect: GitHub (`MD_DIALECT_GITHUB`: tables, strikethrough, task lists,
   permissive autolinks) plus `MD_FLAG_NOHTML`: raw HTML is shown as text, not dropped.
4. Anchors: GitHub's slug rule (below).
5. No size cap: everything is copied into the process's memory (PSRAM); failure is
   `ENOMEM`.
6. Images `![alt](src)` keep only their alt text (shown as `[alt]`, dim, by 9.2.18b/c).

## Steps
1. **Vendor md4c** in `sdk/md4c/`: the newest release from
   `https://github.com/mity/md4c/releases` (0.5.x; take the release tarball, not
   master). Copy unchanged `src/md4c.c`, `src/md4c.h`, `LICENSE.md`. Leave out
   `md4c-html.*`, `entity.*`, `md2html/`, the CMake files, tests. Write
   `sdk/md4c/README.ace` like `sdk/vterm/README.ace` (version, URL, date, file list,
   "upstream unchanged", how to update).
   - Compile `md4c.c` once with the ROM's flags (`xtensa-esp32s3-elf-gcc` with the
     flags `ace.mk` uses, `-Wall -Wextra -Werror`). If it warns, **stop and ask
     Andre** before adding `-w` anywhere (9.2.18c's `uidemo` would inherit it).
     Report the result in the commit message.
2. **Build glue** (no program uses it yet):
   - `sdk/ace.mk`: `ACE_UI_MD := $(wildcard $(ACE_SDK)/ui/md/*.c) $(ACE_SDK)/md4c/md4c.c $(ACE_UI)`,
     with a comment like `ACE_UI_TERM`'s; add `-I $(ACE_SDK)/md4c` to the include
     flags and the md4c/md headers to the SDK header list (line ~62).
   - `sdk/ace-program.cmake`: the same (`ACE_UI_MD`, include dir).
   - `make test-sdk` compares both recipes' output; keep it passing.
3. **Model** in `sdk/ui/md/md_doc.c`, declarations in `sdk/ui/md/md_internal.h`
   (new; private to `sdk/ui/md/`, a file-list comment at its top like
   `ui_internal.h`'s). Names `ui__md_*`. Suggested shapes (Claude may adjust):

```c
enum {                         // run style bits
    UI_MD_BOLD = 1, UI_MD_ITALIC = 2, UI_MD_CODE = 4, UI_MD_STRIKE = 8,
    UI_MD_LINK = 16,           // run.link is the target's index
    UI_MD_ALT = 32,            // image alt text (drawn "[alt]", dim)
    UI_MD_BREAK = 64,          // a hard line break before this run's text (len may be 0)
};
typedef struct { uint32_t off, len; uint8_t style; int16_t link; } ui_md_run; // text[off..off+len)
enum { UI_MD_PARA, UI_MD_HEADING, UI_MD_CODEBLOCK, UI_MD_RULE, UI_MD_TABLE };
typedef struct {
    uint8_t kind, level;       // level: heading 1-6
    uint8_t quote;             // block-quote depth (0: none)
    uint8_t list;              // list depth (0: not in a list)
    uint8_t marker;            // first block of a list item: UI_MD_BULLET, _NUMBER, _TASK, _TASK_DONE; else 0
    bool tight;                // inside a tight list (no gap before it)
    int number;                // UI_MD_NUMBER: the item's number (start + index)
    int first, count;          // runs [first, first+count); for a table: cells instead
    int table;                 // UI_MD_TABLE: index into doc.tables
} ui_md_block;
typedef struct { int rows, cols; uint8_t *align; /* cols; 0 left, 1 center, 2 right */
                 int *cell_first, *cell_count; /* rows*cols, row 0 is the header */ } ui_md_table;
typedef struct { int block; int level; char *text; char *anchor; } ui_md_heading;
typedef struct {
    char *text; size_t text_len, text_cap;      // decoded text all runs point into
    ui_md_run *runs; int nruns, runs_cap;
    ui_md_block *blocks; int nblocks, blocks_cap;
    ui_md_table *tables; int ntables;
    char **links; int nlinks;                  // targets as written (href), owned
    ui_md_heading *headings; int nheadings;
} ui_md_doc;

int  ui__md_parse(ui_md_doc *d, const char *src, size_t len); // 0 or ENOMEM / EINVAL
void ui__md_free(ui_md_doc *d);                                // and zero it
```

   Rules for the md4c callbacks:
   - Text kinds: `MD_TEXT_NORMAL`, `MD_TEXT_CODE` as is; `MD_TEXT_SOFTBR` becomes a
     space (code blocks keep their `\n`: a code block is one run per line, or one run
     with `\n`s, Claude's pick, document it); `MD_TEXT_BR` sets `UI_MD_BREAK` on the
     next run; `MD_TEXT_NULLCHAR` becomes U+FFFD; `MD_TEXT_HTML` (only reached if the
     flags change) as text.
   - `MD_TEXT_ENTITY` arrives raw (`&amp;`): decode `&#N;`, `&#xH;` (invalid or 0 →
     U+FFFD) and a small named table (amp lt gt quot apos nbsp copy reg trade hellip
     mdash ndash laquo raquo deg middot times); an unknown name stays literal.
   - Adjacent text with the same style and link merges into one run.
   - Spans: EM → ITALIC, STRONG → BOLD, CODE → CODE, DEL → STRIKE, A → LINK (push
     the href: `MD_ATTRIBUTE` pieces concatenated, entities in it decoded too), IMG
     → ALT (the children's text is the alt; the src is dropped). Nesting combines bits.
   - Blocks: P, H, CODE, HR, TABLE as above; QUOTE and UL/OL/LI only change the
     depth/marker state for the blocks inside them. Tight lists: md4c's
     `MD_BLOCK_UL_DETAIL.is_tight`; in a tight item the text arrives without a P
     block, so open a PARA for it. `MD_BLOCK_LI_DETAIL.is_task`/`task_mark`
     give the task markers. An empty item (`-` alone) still yields a block with its marker.
   - Tables: count cells per row; rows with fewer cells than the header get empty
     cells, extra ones are dropped (check what md4c already does and test it).
   - Headings: `text` is the plain text of its runs (alt text included, no markers);
     `anchor` by the slug rule: lowercase ASCII letters; keep letters, digits, `-`,
     `_` and every non-ASCII byte; a space becomes `-`; drop the rest. A slug seen
     before gets `-1`, `-2`... (GitHub's rule, counted per document). Empty heading →
     anchor `""`, then `-1`...
   - `md_parse` returning non-zero → free everything, `EINVAL`. Any allocation
     failure → free everything, `ENOMEM`. Invalid UTF-8 in the input is passed
     through (the card draws its replacement character); don't reject it.
4. **Host tests** `sdk/ui/test/test_ui_md_doc.c`, in `kernel/Makefile`'s `test`
   target: compile `md4c.c` like libvterm (own flags; `-w` only on the host if it
   warns, as `VTERM_HOST_CFLAGS`) and link `md_doc.c`. A helper that dumps a doc to
   a compact string (e.g. `P[b:"bold" "plain"] H2#intro[...]`) keeps tests short.
5. **Module file** `.claude/modules/apps/markdown.md` (new): purpose, the decisions
   above in a few lines, a Code map (`sdk/md4c/`, `sdk/ui/md/md_internal.h`,
   `sdk/ui/md/md_doc.c`, the test), a pointer from `.claude/modules/apps/ui.md` and
   the module index in `.claude/design.md`. 9.2.18b/c add their files.

## Tests (host)
- Empty text → 0 blocks, 0 headings. Plain text with no Markdown → paragraphs (blank
  line separates; a single newline joins with a space).
- Every block kind: `# a` to `###### f` (levels), paragraph, fenced and indented
  code (text kept exactly, tabs kept: 9.2.18b expands them), `---`, `> quote`
  (depth 1), `> > nested` (depth 2), table.
- Inline: `**b**`, `*i*`, `***bi***`, `` `c` ``, `~~s~~`, `[t](u)` (link index,
  target "u"), `[**b**](u)` (bold+link), `![alt](x.png)` (ALT, no target), autolink
  `https://x.org` (permissive), hard break (two spaces, and backslash) sets BREAK.
- Entities: `&amp;` `&lt;` `&#65;` `&#x41;` `&#0;` (U+FFFD) `&bogus;` (literal);
  inside a link target.
- Raw HTML `<b>x</b>` and an HTML block show as literal text.
- Lists: bullet depth 1/2/3, ordered with a start (`3.` → 3, 4, 5), tight vs loose,
  an item with two paragraphs (second block has no marker, same depth), task items
  `[ ]` and `[x]`, empty item, list inside a quote (quote and list both set).
- Tables: alignment row `:--`, `:-:`, `--:`; short and long rows; inline styles in
  cells; a table with only a header.
- Headings and slugs: `## Hello, World!` → `hello-world`; `## Ação` keeps the
  non-ASCII bytes; two `## Intro` → `intro`, `intro-1`; `` ## `code` here `` →
  `code-here`; an image in a heading contributes its alt text.
- Merging: `a *b* c` gives 3 runs; `a` + softbreak + `b` gives 1 run "a b".
- Errors: allocation failure (if `md_doc.c` allocates through a hook the test can
  make fail, test ENOMEM and that nothing leaks under ASan/valgrind if available);
  `ui__md_free` twice is safe.

## Commit
Code, tests, build glue, `sdk/md4c/`, the module file, and this plan deleted, in
one commit; `Decisions:`/`Open questions:` in the message (CLAUDE.md).

## Open
- Not built into any program yet: the first user is 9.2.18c (`uidemo`).
