# 17.6d: images from files; mdview and Help show them

## Goal
One call that answers a Markdown view's image requests from files, and the two Markdown programs using it.

Needs 17.6b (`sdk/image`) and 17.6c (`UI_IMAGE`, `ui_md_set_image`).

## Decisions
- `.claude/modules/apps/markdown.md`, "Images in the Markdown view (17.6c)" (the helper is named there); `.claude/modules/apps/image.md` for the conversion.
- Exact interface, in `sdk/ui/ui_md.h`:
  ```c
  // Answer every UI_IMAGE of w from files: src relative to base_dir (an
  // absolute src as is; a src with a scheme, "x://...", fails), read whole
  // (at most 4 MB), converted with img_convert (Floyd-Steinberg, the view's
  // background as bg, fitted to the request's box) and set at once; a file
  // that can't be read or converted fails the image (one stderr line naming
  // the file and the reason). base_dir is copied; call again when the page's
  // folder changes. NULL turns it off. 0, or -1 and errno.
  int ui_md_images_from_files(ui_widget *w, const char *base_dir);
  ```
  It lives in its own file `sdk/ui/md/ui_md_files.c`, so `ACE_UI_MD` gains `ACE_IMAGE` (every program with a Markdown view then carries the decoder: mdview, Help, gopherwin, the IDE if it uses `ui_md`; check the size growth and report it).
- Path joining: `ace_path_resolve` as `programs/wm/help/help.c:232` does for links.
- mdview: after each load, `ui_md_images_from_files(app.md, <the file's folder>)` (`programs/wm/mdview/mdview.c`, `load`, ~line 109).
- Help: the same with the page's folder under `HELP_ROOT` (`help.c` ~line 228).
- Doc images in the ROM (DECISIONS "Documentation on the device (9.12a)", changed 2026-12-17): `kernel/main/rom.cmake:322-335` globs `doc/*.md` only; glob `*.png` too (same name checks, same `/sys/doc/<path>`), not `*.fvb`. Today 19 PNGs, 76 KB; the longest name is 19 characters (limit `rom_name_max` 31). Fix the comment above the loop, which says images are left out.

## Steps
1. `ui_md_files.c` and the recipe change (`sdk/ace.mk`, `sdk/ace-program.cmake`: `ACE_UI_MD` adds `ACE_IMAGE`).
2. mdview and Help call it; `rom.cmake` packs the doc PNGs.
3. Host test in `sdk/ui/test/test_ui_md.c` (fake backend): a page `![a](img.png)` with base dir `programs/tests` (17.6a's fixture): one upload of the fitted size; a missing file: `[alt]` and the stderr line; `http://x/y.png`: fails; an absolute path works.
4. Board: `test/board/boot.t:47-58` lists `/sys/doc` and `/sys/doc/user/apps/gui` (head -3); the new `img/` folders may change those lines: rerun and update. Add a check that `/sys/doc/user/apps/gui/img/player.png` exists. `test/board/mdview.t` gains a page with `![pic](/sys/tests/img.png)`: the WM refused nothing and mdview's stderr has no image error. The look is a hand check (COVERAGE "Checks by hand": an image in mdview, scrolling past it, kshell and back (`UI_LOST`), a too-big image staying `[alt]`).
5. Docs: `doc/developer/gui/ui-md.md` (the helper); `doc/user/apps/gui/mdview.md` (images are shown: formats, fitted to the window width, 1 MP limit); `doc/user/apps/gui/help.md` (pages show their pictures); `doc/internals/` page that describes the ROM disk's contents, if it says the docs carry no images. Code map in `markdown.md`.

## Open
Nothing.
