# 9.26: the Image Viewer (`imgview`)

## Goal
A window program `/sys/wm/imgview [FILE]` that shows a PNG, JPEG, GIF, BMP, FVB or `.fvb.gz` picture fitted to its window. Files opens every image in it, and it hands FVB files to the Pixel Editor for editing.

Needs 17.6b (`sdk/image/`, `<image.h>`, recipe `ACE_IMAGE`): read `doc/developer/image.md` first. If 17.6b's API differs from what is below, follow the header.

## Decisions
- `.claude/modules/apps/imgview.md`, entry "Image viewer (9.26)". The library's limits and conversion: `.claude/modules/apps/image.md`, "Images in documents (17.6)".
- Files: `programs/wm/imgview/imgview.c` (UI: window, menus, slot, timers), `iv_core.[ch]` (pure, host-tested), `test/test_imgview.c`. Build: in `kernel/main/rom.cmake`, `set(program_sources_imgview ${ACE_UI} ${ACE_IMAGE} ${ACE_ZLIB} ${ACE_UTIL_PATH})` and `program_cflags_imgview -w` if zlib needs it (as pixed does, `rom.cmake:121-123`). Add the program wherever the other `/sys/wm` programs are listed (grep `rom.cmake` for `pixed`). Host test: an entry `test_imgview` in `test/host.mk`, like `test_mdview` (`test/host.mk:236`).
- `iv_core.h` (exact):
  ```c
  // A name this viewer opens, by extension (case-insensitive): png jpg jpeg gif bmp fvb, and names ending in .fvb.gz.
  bool iv_is_image(const char *name);
  // FVB (.fvb or .fvb.gz): the files "Edit in Pixel Editor" is offered for.
  bool iv_is_fvb(const char *name);
  // The picture after (dir = +1) or before (dir = -1) `cur` among names[0..n), which is the
  // folder's listing in any order. Only iv_is_image names count, ordered by strcasecmp. Wraps
  // around. If `cur` is not in the list, takes the first name after (or before) where it would be.
  // NULL when no image is in the list.
  const char *iv_neighbor(const char *const *names, int n, const char *cur, int dir);
  // Where a w x h picture sits in a box_w x box_h client area: centered, x/y >= 0.
  void iv_center(int w, int h, int box_w, int box_h, int *x, int *y);
  ```
- Window: `ui_window_new("Image Viewer", 560, 400, UI_RESIZABLE)`, title `name - Image Viewer`. Menu bar: File (Open… Ctrl+O; Edit in Pixel Editor Ctrl+E, disabled unless `iv_is_fvb`; Exit), View (Previous PgUp, Next PgDn; a radio group: Floyd–Steinberg, Ordered, None), Help (About). Left and Right keys also go to Previous and Next. The picture area takes the client area minus a status label one font line high at the bottom. The status reads `photo.jpg  1024x768 -> 600x450  (Floyd-Steinberg)`. With no picture, the area shows `Open an image (Ctrl+O)` centered.
- Open filter: `Images|*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.fvb;*.fvb.gz|All files|*` (syntax as `pixed.c:24`).
- Loading: read the whole file. A name ending in `.gz` is gunzipped in memory with zlib (as `programs/wm/pixed/px_file.c` does). Then `img_decode(data, n, ui_color(UI_COLOR_FACE), &rgb)` once. Keep `rgb` until the next successful open, then free the old one. A failed open shows `ui_message_box_run(win, "Image Viewer", "Can't open NAME: REASON", UI_MB_ERROR)`, and the previous picture and state stay. REASON: EINVAL "not an image this viewer reads", EFBIG "larger than 1 megapixel", ENOMEM "out of memory", anything else `strerror`.
- Showing: `img_fit(&rgb, area_w, area_h, &fit)` then `img_to_fvb(&fit, dither, ...)`. Allocate one slot with `wm_image_alloc` at start and reuse it, since `wm_upload` replaces what it holds. Upload, then point a `ui_image` widget (`sdk/ui/ui.h:885`, `ui_image_set`) at the slot, with the size and the position from `iv_center`. If `wm_upload` fails with ENOMEM, redo fit + FVB once at half the area (each side) and upload. If that fails too, hide the image and show `Not enough graphics memory` in the area. A source that is an FVB and already fits may go through `img_convert` instead, which keeps the bytes unchanged. Either path is fine, as long as the shown sizes are right.
- Resize: on `UI_RESIZED`, cancel the pending timer and start `ui_timer(300, false, ...)`. Re-convert when it fires. A dithering change re-converts at once. `UI_LOST`: upload the current FVB again (keep the last FVB bytes).
- Previous/Next: `opendir` the picture's folder, collect names, `iv_neighbor`, open the result. Nothing happens when there is no picture or no other image.
- Edit: spawn `/sys/wm/pixed PATH` with `posix_spawn` in its own process group, copying `start()`/`start_or_say()` and the SIGCHLD reaper from `programs/wm/mdview/mdview.c:80-104`. The viewer stays open.
- Files: in `programs/wm/files/files_open.[ch]`, rename `FO_PIXED` to `FO_IMGVIEW` (path `/sys/wm/imgview`), chosen for every `iv_is_image` extension. Files keeps its own copy of the extension check (`has_ext`, `has_fvb_gz_ext` already exist), because programs don't share sources. Update the header comment and `test_files.c:185-187`. Add png/jpg/jpeg/gif/bmp checks there. If 17.2h1 is done, the table is in `sdk/util/open_util.c` instead (`OPEN_PIXED` → `OPEN_IMGVIEW`, tests in `sdk/util/test/test_open_util.c`).
- Start menu: `programs/etc/start.menu`, line `Image Viewer = /sys/wm/imgview` next to `Pixel Editor` (line 32).

## Steps
1. `iv_core.[ch]` and `test/test_imgview.c`, then the `test/host.mk` entry. `make test` passes.
2. `imgview.c` and the build entries. It builds, and the ROM has `/sys/wm/imgview`.
3. Files' open table and its tests; `start.menu`.
4. Board: open the 17.6a fixtures (`programs/tests/`, the 64x48 PNG/JPEG/GIF/BMP and `big.jpg`) from Files on the board and take a screenshot (`kernel/tools/screenshot.py -w`) for the doc page, saved as `doc/user/apps/gui/img/imgview.png` (and its `.fvb` if other pages keep both). Check resize, Next/Previous, dithering and Edit on an `.fvb`. If the board is busy (TEST.lock), skip the screenshot and list it in COVERAGE.
5. Docs: new `doc/user/apps/gui/imgview.md` (what it opens, the 16 colors and dithering, menus and keys, the 1-MP limit, the memory fallback, Edit). Link it from `doc/user/apps/gui/README.md` and from `doc/README.md`'s GUI apps line. In `doc/user/apps/gui/files.md`, images now open in the viewer. In `doc/user/apps/gui/pixed.md`, `.fvb` opens in the viewer from Files, and Edit leads here.
6. `.claude/modules/apps/imgview.md` Code map. Mention 9.26 in `image.md`'s users line if needed. COVERAGE "Checks by hand": the viewer (looks, resize, dithering, Next/Previous, Edit, a large JPEG near 1 MP, the ENOMEM fallback with many windows open).
7. Move 9.26 to Part 2 of `TASKS.md` and delete this plan, in the same commit.

## Tests (host, `test_imgview.c`)
- `iv_is_image`: `a.png`, `A.JPG`, `b.jpeg`, `c.Gif`, `d.bmp`, `e.fvb`, `f.FVB.GZ`, `.png` (a hidden file) are images; `g.gz`, `h.txt`, `png` (no dot), `x.png.txt` and the empty string are not.
- `iv_is_fvb`: `e.fvb`, `f.fvb.gz` yes; `a.png`, `x.gz` no.
- `iv_neighbor` on `{"b.png","notes.txt","A.jpg","c.GIF"}`:
  - next of `A.jpg` is `b.png`;
  - next of `c.GIF` wraps to `A.jpg`;
  - previous of `A.jpg` wraps to `c.GIF`;
  - with only one image, its own name comes back;
  - a `cur` not in the list (`b0.png`): next is `c.GIF`, previous is `b.png`;
  - no images in the list gives NULL;
  - `n = 0` gives NULL.
- `iv_center`: 100x50 in 200x100 gives (50, 25); equal sizes give (0, 0); an odd difference rounds down; a picture larger than the box (should not happen) gives (0, 0), never negative.
- Files: the updated `fo_open_with` checks (all seven image names to `FO_IMGVIEW`, `x.gz` still hexedit, `fo_opener_path(FO_IMGVIEW)` is `/sys/wm/imgview`).

## Open
- None new. The 1-MP cap stays provisional (OPEN_QUESTIONS "Images (17.6)").
