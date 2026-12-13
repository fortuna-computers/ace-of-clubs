# Plan: 9.10b Pixel editor, the program (`programs/pixed/`)

## Goal
`/sys/pixed`: a window with a tool column, the palette, a 1:1 preview, the
zoomed pixel grid with scroll bars and a status bar; the File, Edit, View,
Tools, Image and Help menus; open and save FVB through the file dialog; the
unsaved-changes prompt. In the Start menu; the file manager opens `.fvb`
with it. One layer (the program), one tested commit. Effort M.

Needs 9.10a (`px_*` core in `programs/pixed/`) and 9.2.21
(`ui_file_dialog_run`). Check: `ls programs/pixed/px_undo.c; grep -n
ui_file_dialog_run sdk/ui/ui.h`; if either is missing, stop and say so.
Notepad (`programs/notepad/`, plan `notepad-core.md` until built) and
hexedit (`programs/hexedit/`, plan `hexedit-app.md`) are the model for the
window, menus, title, prompt, load and save: if built, copy their patterns.

## Decisions
See `modules/apps/pixed.md`, Decisions, "Pixel editor (9.10)". What the code
needs beyond it:

- Layout (`ui_window_new(title, 560, 400, UI_RESIZABLE)`): left panel 112 px
  wide: six tool buttons (`ui_button_new`, text labels "Pencil", "Line",
  "Rect", "Filled", "Fill", "Pick"; the current one shown pressed/default,
  whatever `ui_button` offers: check `ui.h`), below them the palette widget
  (16 swatches, 2 columns of 8, 14 px squares, plus the primary/secondary
  pair), below that the preview (`ui_image_new`, 96x96, frame on). Right:
  the canvas widget with a vertical and a horizontal `ui_scroll`; bottom: the
  status bar (a label one font row + 4 px). `UI_RESIZED` re-lays out.
- Canvas widget (private proc, `px_canvas.c`): state = image, zoom, scroll
  offset (in image pixels), grid flag, tool, colors, stroke state.
  - PAINT: visible rows only; per row, runs of the same color as one
    `ui_draw_rect`; transparent cells drawn as a checkerboard (zoom >= 4:
    each cell split 2x2 in `UI_COLOR_FIELD` / `UI_COLOR_FACE`; below 4:
    cells alternate by (x + y) parity); grid lines in
    `UI_COLOR_BEVEL_DARK` at zoom >= 4 when on; the area outside the image
    in `UI_COLOR_FACE`. Use `ui_draw_clip` to the widget's damage if the
    library exposes it, else whole widget.
  - Mouse: DOWN (left or right; the other button during a stroke is
    ignored) starts a stroke: `stroke_base` = copy of the image. Pencil:
    `px_line` from the last point to this one on each MOVE (no gaps).
    Line/Rect/Filled: on each MOVE restore the touched area from
    `stroke_base` and redraw the shape. Fill and Pick act on DOWN only
    (Pick sets the primary or secondary color, no undo step). UP: bounding
    rect of the whole stroke -> `px_undo_pixels(u, &stroke_base, r)`, set
    modified, upload the preview. Invalidate only the cells changed
    (`ui_widget_invalidate_rect`), the old and new shape for rubber bands.
  - WHEEL scrolls vertically, with Shift horizontally; MOVE updates the
    status bar even without a button.
- Tools menu: radio items in step with the buttons. Shortcuts: Ctrl+N,
  Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+Z, Ctrl+Y, Ctrl+= (Zoom In), Ctrl+-
  (Zoom Out). Undo/Redo greyed by `px_undo_can_*`; the menu set resent only
  when a state flips (as Notepad).
- Zoom: steps 1, 2, 4, 8, 16, 32; keeps the view's center pixel centered.
  New/Open set `px_fit_zoom`.
- Preview slot: `wm_image_alloc` once; on each change `px_fvb_encode` +
  `wm_upload`; `ui_image_set(preview, slot, w, h)`; on `UI_LOST` upload
  again. Upload failure (ENOMEM on the card): preview left empty, a line on
  stderr, the editor goes on.
- Transparency: Image > "Transparent: Primary Color" (undo step
  `px_undo_transparent`) and "No Transparency" (greyed when none). The
  palette draws a "T" in the transparent swatch.
- New: `ui_input_box_run` "Size (width x height):" with `32x32` (the last
  used size afterwards); `px_parse_size` fails -> an error box "Enter a size
  like 32x32, up to 640x480" and ask again. New image filled with the
  secondary color (white, 15, at start; primary black, 0).
- Canvas Size: same input box, initial text the current size.
- Untitled: name "Untitled", no path; Save on Untitled = Save As. File
  dialog filter `"FVB images|*.fvb|All files|*"`; Save As adds `.fvb` when
  the typed name has no extension.
- Exit codes: 0; 2 usage (`usage: pixed [file]`, more than one argument);
  1 when the WM can't be reached ("pixed: can't reach the window manager:
  ...", as `settings`).
- Open errors: a box "Can't open name: reason" (`px_load`'s err); the
  current image stays. Save errors: a box "Can't save name: reason".

## Steps
1. `programs/pixed/pixed.c` (main, window, menus, file commands),
   `px_canvas.[ch]` (the canvas proc), `px_palette.[ch]` (palette proc);
   `kernel/main/rom.cmake`: `set(program_sources_pixed ${ACE_UI})` (as
   `settings`, `rom.cmake:61`) plus the core's sources, and what registers
   a program folder there.
2. `programs/etc/start.menu`: `Pixel Editor = /sys/pixed` in an
   `[Accessories]` section (create it if 9.4c/9.4d haven't).
3. File manager: `.fvb` -> `/sys/pixed` in the opener table (`fo_open_with`,
   `programs/files/files_ops.c`; a new `FO_PIXED`, and its host test case);
   update `modules/apps/files.md`'s "Open: a built-in table" line.
4. Board test `test/board/pixed.t` (like `settings.t`): usage (exit 2), no
   WM (exit 1), window in `wm list` titled "Untitled - Pixel Editor",
   `pixed /sd/px.fvb` (missing) titled "px.fvb - Pixel Editor", a bad file
   (`echo hi > /sd/bad.fvb`) still opens a window (the box is by hand), gone
   with the program. Drawing, undo, zoom, saving and reopening by hand:
   COVERAGE.md "Checks by hand" gets a Pixel editor list (also: a saved
   file shows on the card through `uidemo`'s image or `wm_upload`, and the
   file manager opens `.fvb` in it).
5. Measure: a 640x480 image of random colors at 1x and 2x, full repaint time
   by eye (and a `printf` of the ms on stderr in a debug build); record it
   in OPEN_QUESTIONS "Pixel editor (9.10)" and, if over ~1 s, tell Andre
   (fallback in that entry).
6. Docs: new `doc/user/apps/gui/pixed.md` (layout, tools and mouse buttons,
   palette and transparency, zoom and grid, menus and keys, undo, sizes up
   to 640x480, FVB and `fvb-convert` on the PC; link from `doc/README.md`
   and `doc/user/apps/gui/README.md`); the file manager's page for `.fvb`;
   a screenshot (`kernel/tools/screenshot.py -w`). `modules/apps/pixed.md`
   Code map; `design.md` already has the row.
7. Build, `make test`, `make board-test BOARD_TEST_ARGS="pixed files"`,
   commit, delete this plan, update the 9.10 row in `TASKS.md`.

## Tests
- Host: the core's tests are 9.10a's; add the `fo_open_with` `.fvb` case
  (and `.FVB`). The canvas proc's run-merging may be a pure helper
  (`px_row_runs(row, n, cb)`) tested in `test_pixed.c`: runs split at color
  changes and at transparent cells.
- Board: `pixed.t` above.
- By hand: each tool with both buttons; pencil drag fast (no gaps); line and
  rectangle rubber band and undo of each; fill inside a ring; Pick; zoom
  in/out keeps center; grid on/off; transparency set/none and the
  checkerboard; canvas grow/shrink and undo; flip; clear; New with bad size;
  Save/Open round trip, raw and RLE (a flat image and a noisy one); the
  unsaved prompt on close/New/Open; preview after kshell (`UI_LOST`).

## Open
- Repaint speed for big noisy images (step 5).
