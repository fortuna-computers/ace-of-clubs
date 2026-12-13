# Plan: 9.12b Help's tree parser (pure C)

## Goal
Turn `doc/README.md`'s nested list of links into a tree of `{text, page}` nodes,
for Help's left pane (9.12c). Pure C, no ui, host-tested on the real README.

**Needs** 9.2.18a (md4c vendored in `sdk/md4c/`).

## Decisions
modules/apps/help.md, "Help (9.12)" (how the README maps to the tree). For the code:

```c
// programs/help/help_tree.h
typedef struct help_node {
    char *text;                 // the link text (UTF-8, inline markup dropped)
    char *page;                 // the link target as written ("user/files.md", "#x" kept)
    struct help_node *child;    // first child, NULL: a leaf
    struct help_node *next;     // next sibling
} help_node;

// Parses md (len bytes). Returns the top-level list's first node (NULL with
// errno EINVAL when the text has no list of links, ENOMEM on allocation failure).
help_node *help_tree_parse(const char *md, size_t len);
void help_tree_free(help_node *n);
// The first node, depth-first, whose page equals page (NULL: none).
const help_node *help_tree_find(const help_node *n, const char *page);
```
- "Contents" (the README itself) is added by the program, not the parser.

## Design
- `programs/help/help_tree.c`: md4c callbacks (`MD_PARSER`, `md_parse`, flags
  as the widget uses, `MD_DIALECT_GITHUB | MD_FLAG_NOHTML`):
  - `MD_BLOCK_LI` enter: start an item; leave: emit it.
  - `MD_SPAN_A` enter: start a link (`detail->href`); text inside it collects the
    link text (`MD_TEXT_NORMAL`, `MD_TEXT_CODE` — the Lua rows use `` `posix` ``);
    leave: append `{text, href}` to the current item's link list.
  - Text outside links is ignored (the commas between links).
  - Emitting an item: one link -> one node, whose children are the nodes of the
    list nested in this item; several links -> one leaf per link, siblings at
    this level (the nested list, if any, goes under the last one; the README has
    none); no link -> its nested children move up to its level.
  - Only the first top-level list counts: lists after it, and list items before
    it, are ignored; paragraphs and headings are ignored.
- A stack of open items (depth = md4c's nesting), no fixed depth limit.

## Steps
1. `programs/help/help_tree.h`, `help_tree.c`.
2. Host tests `programs/help/test/test_help_tree.c` and a `test_help_tree` rule in
   `kernel/Makefile`'s host test list (like `test_ping`), linking
   `sdk/md4c/md4c.c`:
   - Small texts: a flat list; nesting 3 deep; an item with three links ->
     three siblings; an item without a link; code spans in link text; a text
     with no list -> NULL/EINVAL; empty text.
   - The real `doc/README.md` (path from the Makefile, `-DDOC_README=...`): three
     top-level nodes "User documentation", "Developer documentation",
     "Internals"; `help_tree_find(root, "user/apps/shell/sh.md")` found, text
     "sh", its parent "Shell applications"; `"developer/lua/lua-ui.md"` has text
     `ui`. Every node's page exists under `doc/` (walk the tree, `stat`): this
     guards the README's links too.
3. `.claude/modules/apps/help.md` Code map: the two files.
4. `make test`; delete this plan; update the `TASKS.md` row. (No board run: no
   firmware change; the files are not built into `/sys` until 9.12c adds the
   program.)

## Open
- None.
