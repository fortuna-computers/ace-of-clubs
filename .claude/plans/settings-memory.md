# Plan 9.28b: the Settings Memory page

## Goal

An eighth Settings page, **Memory**, after Processes: four stacked horizontal bars (SRAM,
PSRAM by use, PSRAM by process, Flash), each with a title line and a legend, in the style of the
card's RAM map (Ctrl+Shift+F12). Needs 9.28a (`ace_mem_parts`, `plans/mem-parts.md`). Effort M.
Model Sonnet.

## Decisions

DECISIONS "Memory page and ace_mem_parts (9.28)" in `.claude/modules/apps/settings.md` holds the
choices and why. What the code needs beyond it:

- Page area: 352x288 (`programs/wm/settings/settings.c:14-21`, `PAGE_W`/`PAGE_H`); no scrolling.
  Four graphs stacked, each: title line, 14 px bar, legend of up to 6 parts in two columns (3 rows,
  column 1 = parts 0-2, column 2 = parts 3-5, as the card's map fills by column), a small gap.
  Use `ui_font_height` for row pitch; if four graphs don't fit in 288 px with the real font, shorten
  the gaps first, then the titles (one line each, never wrapped). Legend entry: a swatch
  (7x7 with an edge), the name, the size right-aligned in its column ("1234 KB", rounded as the card
  does: `(bytes + 512) / 1024`; "12.3 MB" over 9999 KB).
- Titles:
  - `SRAM 512 KB: 120 KB free, largest 96 KB` (free and largest from `ace_mem_info().internal`).
  - `PSRAM 8192 KB: ... free, largest ...` (`ace_mem_info().psram`).
  - `PSRAM by process: N processes`.
  - `Flash 16384 KB` (16 MB shown as KB like the others).
  The totals in the titles are the sums of the parts' bytes (SRAM 512 KB, PSRAM 8 MB, flash 16 MB).
- Colors (the page's own, by position in the part list; card palette indices, the same the card's
  map uses for its first five: 8, 9, 3, 6, 12, then 14 for a sixth used part): kind
  `ACE_MEM_USED` takes the next color of that list, `ACE_MEM_FRAGMENTED` a dotted fill
  (white dots on black every 2 px: the palette has no gray, `doc/developer/formats.md:12`),
  `ACE_MEM_FREE` black. The bar has a 1 px edge in the text color; segments placed by running total
  so they fill the bar exactly (card: `~/prj/fortuna-graphics-card/src/memmap/memmap.c`, `draw_bar`).
  Scale = max(sum of parts, title total).
- PSRAM by process, built by the page from `ace_proc_list` (as `page_processes.c` reads it) and
  the PSRAM parts:
  - processes sorted by `mem_psram`, largest first (ties by pid); ended rows skipped;
  - up to 4 processes: each by name; more than 4: the 3 biggest by name + `Others` (the rest summed);
  - a name used by two shown processes becomes `name (pid)` for both; names cut to fit 15 chars;
  - `Not programs` = PSRAM total - Free - the processes' sum (clamped at 0), so it holds kernel,
    stacks, RAM drive and fragmentation; `Free` = the PSRAM part `Free`.
  - Processes and Not programs are kind used (colors by position); Free is free (black).
- Refresh: a 2 s `ui_timer` while shown (start in `shown`, cancel in `hidden`, as
  `page_processes.c:101-120`), and once on show. A failing call shows the bar empty and the title
  `SRAM: can't read (message)`. The flash parts are read once (they don't change).
- The page has no config keys (empty model: Apply/Revert/Restore disabled, as Processes).

## Steps

1. `settings_text.[ch]` (plain C, host-tested), new functions:
   - `stx_mem_kb(size_t bytes, char *out, size_t n)`: "1234 KB" / "12.3 MB".
   - `stx_mem_title(...)` for the heap titles (memory name, total, free, largest).
   - `stx_mem_by_process(const ace_proc_info_t *rows, int n, const ace_mem_part_t *psram, int np,
     ace_mem_part_t *out, int max)`: the by-process list as above; returns the count.
2. `settings_widgets.[ch]`: a page-local stacked bar widget (not in `sdk/ui`: nothing else needs it
   yet) drawing the bar from parts and a color per part (`sw_stackbar_new(parent, x, y, w, h)`,
   `sw_stackbar_set(w, const ace_mem_part_t *parts, const int *colors, int n, size_t scale)`), and
   the legend (a widget or plain labels and swatches; one repaint per refresh, not one per part).
   The color-by-kind rule is a small pure function in `settings_text` so the host tests cover it.
3. `page_memory.c`: `settings_page page_memory` (`build`, `shown`, `hidden`, `load`), added to
   `pages[]` after `&page_processes` (`settings.c:23-25`) and to `settings.h`'s externs; the new
   file in the program's source list (check how `page_processes.c` is listed in `kernel/main/rom.cmake`).
4. Code map of `.claude/modules/apps/settings.md`: `page_memory.c`, the new `settings_text` and
   `settings_widgets` functions.
5. Docs: `doc/user/apps/gui/settings.md` gets a **Memory** page section (what each bar shows, each
   part in one line, what fragmentation means: free holes under 4 KB, links to
   `doc/developer/ace/ace-mem.md`). A screenshot only if the doc's other pages have them
   (`kernel/tools/screenshot.py`).

## Tests

- Host (`programs/wm/settings/test/test_settings.c`):
  - `stx_mem_kb`: 0, 511 bytes (0 KB), 512 (1 KB), 9999 KB, 10000 KB as MB.
  - `stx_mem_by_process`: 0 processes (Not programs + Free only); 4 processes (4 names, no
    Others); 5 (3 + Others with the sum of the two smallest); a name clash among the shown ones
    gives `(pid)` on both; a clash between a shown and an Others one does not; ended rows
    skipped; processes summing past total - free clamp Not programs at 0; ties sorted by pid.
  - Colors by kind: used parts get 8, 9, 3, ... in order, fragmented and free their fills,
    a used part after a free one still takes the next used color.
- Board (`test/board/settings.t`): open Settings on the Memory page if the smoke test can select a
  page (follow what it does for Processes); else only that Settings still starts and ends cleanly.
- Hand check (add to `.claude/COVERAGE.md` "Checks by hand"): the page's look, the four bars fit
  without clipping, the colors read apart, the bars move when a big program starts (e.g. `imgview`
  on a large photo), fragmentation shows after opening and closing a few windows.

## Open

- If the dotted fill for Fragmentation reads badly next to black Free, Andre picks a color.
