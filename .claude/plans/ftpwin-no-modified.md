# 17.2g `ftpwin`: no Modified column

Goal: both panes of `ftpwin` list only Name and Size; the Modified column goes.

## Decisions
- `.claude/modules/apps/ftp.md` "No Modified column (17.2g)".
- Columns: `{ "Name", 0, UI_ALIGN_LEFT }, { "Size", 70, UI_ALIGN_RIGHT }` (Name fills the rest).
- `fp_row_text` returns `"NAME\tSIZE"` (empty SIZE for a folder or an unknown size).
- Keep `ftp_entry.mtime` and its parsing in `sdk/ftp/` (the CLI and the library are untouched).

## Steps
1. `programs/wm/ftpwin/ftpwin.c:1481-1490`: drop the "Modified" entry from `cols[]` and pass 2 to `ui_list_set_columns`.
2. `programs/wm/ftpwin/ftp_pane.c:32-35`: drop the `date` buffer and the `fmt_date` call; `snprintf(out, size, "%s\t%s", e->name, sz)`. Remove `#include "fmt_util.h"` there only if nothing else in the file uses it (`fmt_size` probably does).
3. `programs/wm/ftpwin/ftp_pane.h:14`: comment says `"NAME\tSIZE"`.
4. `programs/wm/ftpwin/test/test_ftp_pane.c:33-40`: expect `"Apple.c\t5 B"`, `"alpha\t"`, `"link\t"`, and `strcmp(row, "f\t2.0 KB") == 0` (the mtime is now ignored: that check proves the date is gone).
5. `doc/user/apps/gui/ftp.md:72`: "with the Name and Size columns".
6. `.claude/COVERAGE.md` `ftpwin.t` "Left out (by hand)": add "the panes show Name and Size only, Name not cut short (17.2g)".
7. `TASKS.md`: move 17.2g to Part 2 (done) and delete this plan file in the same commit; add the new hand check to the module's notes only if needed.

## Tests
- Host: `test_ftp_pane` as in step 4 (`make test` in `kernel/`, or the ftpwin test target).
- Board: `make board-test BOARD_TEST_ARGS="ftpwin"` still passes (it checks no columns).
- By hand: the look (step 6).

## Open
Nothing.
