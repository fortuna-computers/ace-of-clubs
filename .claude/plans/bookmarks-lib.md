# 17.2e1: shared bookmarks (list module and Organize dialog)

## Goal
Two SDK pieces that every program with bookmarks shares: a pure list of `URL<TAB>title` lines
with its file (`sdk/util/bookmarks.[ch]`) and the modal Organize dialog
(`sdk/ui/ui_bookmarks.h`, source in `sdk/ui/bm/`). `ftpwin` (17.2e2) uses them first, and
`gopherwin` (17.1f) after it. This task does not touch either program.

## Decisions
- `.claude/modules/apps/ui.md`, entry "Bookmarks list and Organize dialog (17.2e)".
- What the code needs beyond the entry:
  - `sdk/util/bookmarks.h`, recipe `ACE_UTIL_BM := $(ACE_SDK)/util/bookmarks.c` (in `sdk/ace.mk`,
    `sdk/ace-program.cmake` and `kernel/main/rom.cmake`, next to `ACE_UTIL_FMT`):
    ```c
    #define BM_MAX       100   // bookmarks in a list
    #define BM_TITLE_MAX 80    // bytes, cut at a UTF-8 boundary
    typedef struct bm_list bm_list;           // opaque
    bm_list *bm_new(void);                    // NULL + ENOMEM
    void bm_free(bm_list *l);                 // NULL is fine
    int bm_parse(bm_list *l, const char *text, size_t len);   // replaces the contents
    char *bm_format(const bm_list *l, size_t *len);           // malloc'd, caller frees
    int bm_load(bm_list *l, const char *path);   // missing file = empty list, 0
    int bm_save(const bm_list *l, const char *path);  // PATH.tmp then rename
    int bm_count(const bm_list *l);
    const char *bm_url(const bm_list *l, int i);
    const char *bm_title(const bm_list *l, int i);
    int bm_add(bm_list *l, const char *url, const char *title);  // at the end; ENOSPC at BM_MAX
    int bm_rename(bm_list *l, int i, const char *title);
    int bm_move(bm_list *l, int i, int delta);  // -1 up, +1 down; at an end: 0, no change
    int bm_delete(bm_list *l, int i);
    ```
    0 / -1 and errno (EINVAL for a bad index, an empty URL or a URL containing a tab or a
    newline). Indexes count only the good lines. A line without a tab (and any non-empty line
    that doesn't parse) is kept in its place and written back as it was, never shown. Blank
    lines are dropped. Titles: a tab or newline becomes a space, then the text is cut at 80
    bytes, never inside a UTF-8 sequence. An empty title is allowed (the program shows the URL).
    A missing final newline is fine, and `bm_format` ends every line with `\n`. `bm_load` with
    a file over 64 KB returns EFBIG and leaves the list empty (100 lines of URL and title are far
    below that).
  - `sdk/ui/ui_bookmarks.h` + `sdk/ui/bm/ui_bookmarks.c`, recipe
    `ACE_UI_BM := sdk/ui/bm/*.c + $(ACE_UTIL_BM) + $(ACE_UI)`, built like `ACE_UI_MD`
    (`sdk/ace.mk:128`, `sdk/ace-program.cmake:141`). `ACE_UI`'s glob is `ui/ui_*.c` only, so
    programs without bookmarks don't link it:
    ```c
    // Modal "Organize Bookmarks" dialog over owner. Edits list in place and saves it to path
    // after each change (a failed save shows an error box naming path and the error; the change
    // stays in memory). Returns the index picked with Open (or a double click / Enter on a row),
    // -1 on Close or Esc, or -1 and errno on failure to build.
    int ui_bookmarks_run(ui_window *owner, const char *title, bm_list *list, const char *path);
    ```
    Layout: a `ui_list` of the titles (an empty title shows the URL) on the left, the buttons
    Open, Rename..., Move Up, Move Down, Delete and Close in a column on the right, about
    420x280. The buttons are dim without a selection, Move Up on the first row and Move Down on
    the last. Rename asks in `ui_input_box_run` (initial = the title, limit 80 bytes). Delete asks
    `Delete "TITLE"?` (Yes/No). After a move the moved row stays selected. The owner rebuilds its
    menu after the dialog in every case: the dialog does not report whether anything changed.

## Steps
1. `sdk/util/bookmarks.[ch]`, the `ACE_UTIL_BM` recipe in the three build files, host test
   `sdk/util/test/test_bookmarks.c` (block in `test/host.mk`, like `test_path_util`;
   `mkdtemp` for the file cases).
2. `sdk/ui/ui_bookmarks.h`, `sdk/ui/bm/ui_bookmarks.c`, recipe `ACE_UI_BM` (touch
   `kernel/main/rom.cmake` after adding the folder: the globs are read at configure time), host
   test `sdk/ui/test/test_ui_bookmarks.c` over the fake WM, with scripted timers answering the
   boxes, as in `test_ui_doc.c`.
3. Nothing in `/sys` uses it yet: build an existing program with the recipe only if the build
   files need checking (`make` must still link).
4. Docs: `doc/developer/util.md` gets a `bookmarks.h` section (the file format, limits, every
   function). `doc/developer/gui/ui.md` gets the Organize dialog next to the other standard
   dialogs (font, file, find). The SDK recipe table, wherever `ACE_UTIL_FMT` is listed
   (`grep -rn ACE_UTIL_FMT doc/`), gets `ACE_UTIL_BM` and `ACE_UI_BM`.
5. Code map: `.claude/modules/apps/ui.md` gets `bm/ui_bookmarks.c` and
   `sdk/util/bookmarks.[ch]` (the list exists for the dialog's users). If a module file
   already maps `sdk/util/` (`grep -rln "path_util" .claude/modules`), list `bookmarks.[ch]`
   there instead.
6. Commit; delete this plan in the same commit; move 17.2e1 to Part 2 of `TASKS.md`.

## Tests (host)
- Parse: 3 good lines, a blank line, a line without a tab, a line with only a tab
  (empty URL): count 3 (the empty-URL line kept raw), format gives the 3 lines plus the 2 bad
  ones in their places, the blank line gone.
- Round trip: `parse(format(x)) == x`; no final newline in the input; CRLF lines (the `\r` is
  stripped from the title).
- Add: a title with a tab and a newline (spaces); a title of 100 bytes cut to 80; a title whose
  80th byte is inside a 3-byte character cut before it; an empty URL or one with a tab: EINVAL;
  the 101st: ENOSPC, list unchanged.
- Move: up of the first and down of the last change nothing and return 0; a move past raw
  lines keeps the raw lines in their places relative to their neighbors (the swap is between
  good entries only); delete of the middle; rename; bad indexes EINVAL.
- File: load of a missing file (empty, 0); save then load equal; save leaves no `.tmp`; save
  into a missing folder fails with ENOENT and the old file is untouched; a 65 KB file: EFBIG.
- Dialog: Open on the second row returns 1; Close returns -1; Delete with Yes removes the row
  and the file has one line less; Delete with No changes nothing; Rename saves the new title;
  Move Down then the file order; a save to an unwritable path shows the error box (the
  scripted timer answers it) and the list keeps the change.

## Open
- None.
