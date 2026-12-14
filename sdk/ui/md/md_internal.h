// The Markdown view's private declarations (ui_md.h, 9.2.18c, is the interface).
// Each file in sdk/ui/md/ has one job:
// - md_doc.c: the document model: md4c's callbacks turned into blocks, styled
//   text runs, link targets and headings with their anchors (pure, no drawing).
// 9.2.18b (layout) and 9.2.18c (the widget) add their files here.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Run style bits.
enum {
    UI_MD_BOLD = 1, UI_MD_ITALIC = 2, UI_MD_CODE = 4, UI_MD_STRIKE = 8,
    UI_MD_LINK = 16,    // run.link is the target's index in doc.links
    UI_MD_ALT = 32,     // image alt text (drawn "[alt]", dim)
    UI_MD_BREAK = 64,   // a hard line break before this run's text
};

// text[off .. off+len) of the document; link is -1 without UI_MD_LINK.
typedef struct { uint32_t off, len; uint8_t style; int16_t link; } ui_md_run;

enum { UI_MD_PARA, UI_MD_HEADING, UI_MD_CODEBLOCK, UI_MD_RULE, UI_MD_TABLE };
enum { UI_MD_BULLET = 1, UI_MD_NUMBER, UI_MD_TASK, UI_MD_TASK_DONE };

typedef struct {
    uint8_t kind;
    uint8_t level;      // heading 1-6
    uint8_t quote;      // block-quote depth (0: none; capped at 255)
    uint8_t list;       // list depth (0: not in a list; capped at 255)
    uint8_t marker;     // first block of a list item: UI_MD_BULLET.. ; else 0
    bool tight;         // innermost list is tight (no gap before the block)
    int number;         // UI_MD_NUMBER: the item's number (start + index)
    int first, count;   // runs [first, first+count); not used by a table (cells are)
    int table;          // UI_MD_TABLE: index into doc.tables
} ui_md_block;

// Cell (r, c) is at index r*cols + c; its runs are [cell_first, cell_first+cell_count).
// Row 0 is the header. Short rows have empty cells, extra cells are dropped.
typedef struct {
    int rows, cols;
    uint8_t *align;     // cols entries: 0 left (and default), 1 center, 2 right
    int *cell_first, *cell_count;
} ui_md_table;

// text: the heading's plain text; anchor: GitHub's slug ("hello-world", "intro-1").
typedef struct { int block; int level; char *text; char *anchor; } ui_md_heading;

typedef struct {
    char *text;                 // decoded text every run points into, NUL-terminated
    size_t text_len, text_cap;
    ui_md_run *runs;            int nruns, runs_cap;
    ui_md_block *blocks;        int nblocks, blocks_cap;
    ui_md_table *tables;        int ntables, tables_cap;
    char **links;               int nlinks, links_cap;   // targets as written, owned
    ui_md_heading *headings;    int nheadings, headings_cap;
} ui_md_doc;

// Parses src[0..len) (GitHub dialect, raw HTML shown as text) into d, which
// is overwritten. Returns 0, ENOMEM (and d is empty) or EINVAL (the same).
// A code block is one run with its lines joined by '\n' (no trailing one).
int ui__md_parse(ui_md_doc *d, const char *src, size_t len);

// Frees everything and zeroes d; safe to call twice.
void ui__md_free(ui_md_doc *d);

// The allocator md_doc.c uses; tests replace it to make allocations fail.
extern void *(*ui__md_realloc)(void *p, size_t n);
