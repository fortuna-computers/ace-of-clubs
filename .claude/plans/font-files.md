# Plan: font files and a generic font chooser (18.5.2a, 18.5.2b, 18.5.2c)

Three tasks, each its own commit. Delete this file with the last.

Decision: `modules/apps/ui.md` "Font files (18.5.2)". 18.7 (text themes) builds on this.

## Facts (checked)

- The card: font slots 0-15; 0-4 built in (fortuna 7x14, toshiba 8x15, vga 8x16, ibm 8x16,
  tiny5 6x9), 5-7 empty, 8-15 uploadable (`~/prj/fortuna-graphics-card/doc/protocol.md:84-92`).
  A mode switch empties 8-15 (the program gets `UI_LOST` / `WM_EV_LOST`).
- FVF format: `doc/developer/formats.md` "FVF fonts" (magic `FF`, version, format, cell
  width and height at bytes 4 and 5, ...). The converter is the card project's
  `fvf-convert` (card `doc/DECISIONS.md` 2026-11-27, "Font converter"): a text description
  (`size 7x14`, `range`, `replacement`) plus a PNG sheet.
- Client side: `wm_font_alloc` / `wm_font_free` / `wm_upload` (`sdk/wm/wm_client.h:171-181`).
  Slots are handed out by the WM from one card-wide pool (`programs/wm/wm/wm_alloc.c`), so
  all programs share the 8 font slots. `wmtest` already allocates font slots
  (`programs/tests/wmtest/wmtest.c:358,540-545`); no program has uploaded a font and drawn
  with it yet.
- `sdk/ui`: widgets hold an int font; `ui_widget_set_font` accepts 0-4 (`ui.h:190-191`).
  Cell sizes: `ui__font_cell` (`ui_paint.c:461-471`, table of 5), and `ui_text_width` /
  `ui_font_height` index that table directly (`ui_paint.c:482,487`); `ui__font_cell` has 15
  callers in `sdk/ui`.
- Font dialog: `ui_font_dialog`, `ui_font_dialog_font`, `ui_font_dialog_run(owner, title, int
  *font)` (`ui.h:1023-1037`, `sdk/ui/ui_fontdlg.c`). Callers: `frotz/zui.c:198`,
  `term/term_settings_ui.c:75`, `notepad/notepad.c:412`, `ide/ide_settings.c:174` (with its own
  name table `ide_settings.c:15`), `demos/uidemo/uidemo.c:756`, `tests/uitest/uitest.c:1255,1304`.
  Lua `ui.so`: `font` property 0-4 (`programs/lualib/ui.so/lui_object.c:644-647,829`).

## 18.5.2a Smoke test: upload a font and draw with it (stop and report)

1. Fonts to ship (Andre: sizes between tiny5 6x9 and fortuna 7x14 are what he needs most):
   X11 misc-fixed 6x10 (public domain) and Terminus 6x12 (OFL), plus Terminus 10x20 (OFL)
   for a large size. If one of them has no clean source, take another 6x10-6x13 font
   (misc-fixed 6x13, Spleen 6x12). Keep the license text next to the files. Convert each once on the PC with
   the card project's `fvf-convert` (build it there; this repo gets no new tool), and check in
   the `.fvf` files and the license under `programs/fonts/` (packed as `/sys/fonts/` by the
   plain-file rule of `kernel/main/rom.cmake:3`; check that a subfolder of plain files is not
   taken for a program folder, and if it is, add the folder the way `cpm`'s disk is added,
   `rom.cmake:508-515`). Write in `programs/fonts/README` how they were made (source URL,
   version, command line).
2. `programs/tests/fontsmoke/fontsmoke.c`: open a window, `wm_font_alloc`, `wm_upload` of
   each file, draw a line of sample text in each slot (`fc_text` through `wm_draw`), log the
   slot, the upload's result, the card's free memory before and after (info query), then
   wait for a key and free the slots.
3. Run it on the board, take a screenshot (`kernel/tools/screenshot.py`), and **stop**:
   report to Andre (does the text draw, in the right size, how much card memory each font
   takes). The rest is built only after his OK.

## 18.5.2b Font names in the widget library

New header `sdk/ui/ui_font.h` (part of `ACE_UI`):
```c
#define UI_FONT_NAME_MAX 128
// A font name is "0".."4" (built in) or the path of an .fvf file.
// The slot to pass to ui_widget_set_font: the built-in number, or a font slot (8-15) holding
// the file, uploaded on the first call for that path and kept for the process. -1 and errno:
// ENOENT/EACCES (the file), EINVAL (not an FVF, bad header, a name that is neither),
// ENOSPC (no free card font slot), ENOMEM (the card has no room). Callers fall back to 0
// and log the name and error.
int ui_font_load(const char *name);
// Cell size of a slot (built in or loaded). 0, or -1 and EINVAL.
int ui_font_cell(int slot, int *cell_w, int *cell_h);
// "Fortuna 7x14" for "0", or the file's base name without .fvf plus its size
// ("terminus-10x20 10x20" -> keep it short: "Terminus 10x20" when the file name is
// terminus.fvf). For lists.
int ui_font_display_name(const char *name, char *out, size_t n);
// The fonts the dialog lists: the 5 built in, then /sys/fonts/*.fvf, then /sd/fonts/*.fvf,
// each sorted by name. Fills up to max names (each UI_FONT_NAME_MAX), returns how many.
int ui_font_list(char (*names)[UI_FONT_NAME_MAX], int max);
```
Steps:
1. A process-wide table: path, slot, cell size, the file's bytes kept (to upload again on
   `UI_LOST`; fonts are a few KB). `ui__font_cell` and `ui_text_width` / `ui_font_height` read
   the table for slots 8-15 (no more direct `cells[]` indexing).
2. `ui_widget_set_font` accepts 8-15 for slots in the table (EINVAL otherwise).
3. On `UI_LOST` the library uploads the loaded fonts again before the program's own handler
   runs (where images are handled today: grep `UI_LOST` in `ui_window.c`).
4. Lua: the `font` property accepts a string name too (`ui_font_load`), number stays.
5. Host tests (`sdk/ui/test/`): FVF header parsing (good, short, bad magic, zero size),
   name rules ("0"-"4", "5" refused, a path), display names, list order, cell lookup for
   loaded and unknown slots. The backend's upload is stubbed as in the other host tests.
6. Docs: a new `doc/developer/gui/` page for `ui_font.h` (listed in `doc/README.md`),
   `formats.md` (where font files live), `doc/user/` fonts: `/sd/fonts` takes your own `.fvf`.
   `modules/apps/ui.md` Code map: `ui_font.c`.

## 18.5.2c The font dialog works on names; programs move to it

1. API change (all callers updated in this commit):
   ```c
   ui_window *ui_font_dialog(ui_window *owner, const char *title, const char *initial,
                             ui_cb cb, void *user);
   const char *ui_font_dialog_font(ui_window *dlg);   // the picked name, valid until the callback returns
   int ui_font_dialog_run(ui_window *owner, const char *title, char *font, size_t size);
   ```
   An unknown initial name is still accepted (it may be a file not in the folders): it is
   added to the list as the first row.
2. The dialog: the list of `ui_font_list` names shown by `ui_font_display_name`, a preview of
   sample text in the selected font (loading it), OK / Cancel, and **Browse...**: the Open
   file dialog (`ui_file_dialog`, 9.2.21) filtered to `*.fvf`; the chosen file joins the list
   and is selected. Keep the current keys (Enter, double click, Esc).
3. Callers: notepad, frotz, term, IDE, uidemo, uitest store and read a name. Their config keys
   (`notepad.font`, `frotz.font`, `term.font`, `ide.font`) keep working with numbers, which are
   names; a file name is stored as its path. The IDE's own `font_name` table goes (use
   `ui_font_display_name`). Note: 18.7 later replaces the notepad, frotz and term keys by text
   themes; the IDE keeps its key.
4. Tests: `uitest`'s font dialog checks use names; a board test that picks a built-in font in
   `uitest` still passes; host test for the "unknown initial goes first" rule.
5. Docs: the font dialog part of `doc/developer/gui/`, each program's page where it says
   "font 0-4" (`doc/user/configuration.md` table rows for `notepad.*`, `frotz.*`, `term.*`,
   IDE page).
6. Hand check (COVERAGE): notepad View > Font..., pick Terminus 10x20, text redraws in it;
   restart notepad, the font is kept; Browse... to a font copied to `/sd/fonts`.
