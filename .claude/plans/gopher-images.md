# 17.1g: `gopherwin` shows image items

## Goal
Clicking a Gopher image item (or opening an image URL in the address field) shows the picture in the window, as a page of its own, fitted to the view's width. Back returns to the menu.

Needs 17.1e (`gopherwin` with item actions and Save Page As), 17.6b (`sdk/image`, `<image.h>`, recipe `ACE_IMAGE`) and 17.6c (`UI_IMAGE`, `ui_md_set_image`, `ui_md_image_failed`). Read `doc/developer/image.md` and the Images section of `doc/developer/gui/ui-md.md` first; if their APIs differ from what is below, follow the headers.

## Decisions
- `.claude/modules/apps/gopher.md`, "Gopher images (17.1g)"; the view's side in `.claude/modules/apps/markdown.md`, "Images in the Markdown view (17.6c)".
- What the code needs beyond the entries:
  - **Image types:** a static `is_image_type(char t)` in `gopherwin` (`g`, `I`, `p`). It is tested before `gopher_type_action` in the link/open path, so those types no longer reach the binary download that 17.1e wrote (`GOPHER_ACT_BINARY` "and image types until 17.1g"). `sdk/gopher` is not changed; `gopher_type_label` keeps `[IMG]` for `g`/`I` (`p` shows as unknown in menus; that is fine: its link still opens).
  - **Fetch:** the same `gopher_job_start` as a page (memory sink, `GOPHER_ITEM_MAX` 1 MB). The raw bytes go where 17.1e keeps the current page's raw answer (for Save Page As); no `gmd_utf8`, no `gopher_page_parse`.
  - **NAME:** the selector's last `/` part, or `image` when that is empty.
  - **The page:** Markdown `![NAME](<URL>)` (URL from `gopher_url_format`; NAME escaped as 17.1b's `gopher_md` escapes text: reuse its escaping, adding a small `gmd_image(const char *name, const char *url, size_t *len)` to `gopher_md.[ch]` if that is cleanest, with a host check) set with `ui_md_set_text`.
  - **`UI_IMAGE`:** answered inside the callback from the kept raw bytes: `img_convert(raw, n, req->max_w, req->max_h, BG, IMG_DITHER_FS, &fvb, &fvb_n, &w, &h)`, where BG is the palette index of the view's background (as `ui_md_images_from_files` picks it, 17.6d, if done; otherwise the index of `ui_color(UI_COLOR_FACE)` or the view's paper color: read `ui_md.c`'s paint). Then `ui_md_set_image`, free `fvb`. Failure: `ui_md_image_failed`. A request that comes on a non-image page (an `![...]` cannot appear there: 17.1b escapes `!` and `[`) is answered with `ui_md_image_failed`.
  - **Truncated** (the job reports `truncated`): don't convert; `ui_md_image_failed`, status `Image over 1 MB: use Save Page As`.
  - **Status:** success `NAME  SWxSH -> WxH, N KB` (source size from `img_info`, N = raw KB). Failure `Can't show NAME: REASON`, REASON as imgview words them: EINVAL `not an image this viewer reads`, EFBIG `larger than 1 megapixel`, ENOMEM `out of memory`, ENOSPC (from `ui_md_set_image`) `not enough graphics memory`, else `strerror`.
  - **stderr:** besides 17.1d's `gopherwin: URL: N bytes`, one line `gopherwin: image SWxSH -> WxH` or `gopherwin: image: REASON`.
  - **History:** leaving an image page pushes its entry with `page = NULL` (`gopher_hist_push` allows it, `sdk/gopher/gopher_hist.h:30`), so Back/Forward fetch it again; the scroll position is kept as for other pages. 17.1d's "Back with a dropped page fetches it again" path handles this; make sure it takes the image path by type.
  - **Reload** fetches again and so fits the current width. No resize handling (17.6c clips).
  - **Save Page As** (17.1e) saves the raw bytes unchanged; its suggested name is NAME.
  - **Build:** add `${ACE_IMAGE}` to `program_sources_gopherwin` in `kernel/main/rom.cmake` (unless 17.6d already made `ACE_UI_MD` include it). Check the stack: `img_convert` runs on the main thread (32 KB set by 17.1d); measure the high-water mark with a 1-MP JPEG and raise it if needed, noting the figure in the module file.

## Steps
1. `is_image_type`, the image path in open/link/Back/Forward/Reload, the page text, `UI_IMAGE` handling, status and stderr lines; the build line.
2. Host check if `gmd_image` is added (`test_gopher_md.c`: a name with `]`, `*`, `(`; the URL with a space round-trips through md4c's model as an image span with that src).
3. Board test in `test/board/gopherwin.t` (after its existing loopback cases, same `nc -l 5300` pattern): serve `/sys/tests/img.png` (17.6a's 64x48 fixture) with `nc -l 5300 < /sys/tests/img.png > REQ &`, spawn `gopherwin gopher://127.0.0.1:5300/I/img.png` with stderr to a file, wait 2 s; the log has `gopherwin: image 64x48 -> 64x48`; `REQ` holds `/img.png\r\n`; the WM refused nothing. Second case: serve a text file as `I`: the log has `gopherwin: image: not an image this viewer reads` and the window stays.
4. COVERAGE: the two board checks under `gopherwin.t`; "Checks by hand": floodgap's image items (a GIF and a JPEG) show, Back returns to the menu at its scroll, Reload after a resize refits, Save Page As writes the original file, conversion time of a large JPEG (note it against OPEN_QUESTIONS "Gopher GUI (17.1)").
5. Docs: `doc/user/apps/gui/gopher.md`: image items open in the window (formats PNG, JPEG, GIF, BMP; 16 colors, dithered; fitted to the width when opened, Reload refits; limits 1 MB file, 1 megapixel); to keep the file, Save Page As. Remove whatever 17.1e wrote there about images being saved.
6. `.claude/modules/apps/gopher.md` Code map: any new function or file; the stack figure. Remove the "Image conversion on the UI thread" entry from OPEN_QUESTIONS if the board time is fine (under ~1 s for a 1-MP JPEG), else leave it with the figure.
7. Move 17.1g to Part 2 of `TASKS.md` and delete this plan, in the same commit.

## Open
- Conversion on the UI thread (OPEN_QUESTIONS "Gopher GUI (17.1)").
