# 17.6c: images in the Markdown view

## Goal
`ui_md` shows images: it asks the program for each one as it nears the view, uploads the FVB it gets to a card slot and lays it out in place of `[alt]`.

Needs 17.6b only for its tests' FVB data (the widget takes FVB bytes; it does not link `sdk/image`).

## Decisions
- `.claude/modules/apps/markdown.md`, "Images in the Markdown view (17.6c)".
- Exact interface, in `sdk/ui/ui.h` (the event) and `sdk/ui/ui_md.h`:
  ```c
  // ui.h, after UI_LINK:
  UI_IMAGE,   // Markdown view: an image is wanted (arg: const ui_md_image_req *)

  // ui_md.h:
  typedef struct {
      int index;          // the request's id: echo it in the answer (opaque, unique across pages)
      const char *src;    // as written ("pic.png", "gopher://...", "../img/a.gif")
      const char *alt;    // "" when none
      int max_w, max_h;   // the box it may take, in px
  } ui_md_image_req;      // valid during the callback only

  // The answer to a UI_IMAGE, during the callback or later. fvb: an FVB file
  // (n bytes, copied). 0, or -1 and errno: EINVAL (bad index, not an FVB,
  // index already answered), ENOSPC (over the view's budget, or the card has
  // no room: the image stays "[alt]"). Ignored (0) when the page changed
  // since the request: index answers are per ui_md_set_text.
  int ui_md_set_image(ui_widget *w, int index, const void *fvb, size_t n);
  // No image for index: "[alt]" stays. 0, or -1 and EINVAL.
  int ui_md_image_failed(ui_widget *w, int index);
  ```
  A page change between request and answer: `ui_md_set_text` bumps a page counter; an answer for an index the new page also has would be wrong, so a stale answer must be told apart. Do it by giving each page's indexes a base that grows (`index` = page base + n) and documenting that `index` is opaque; the program only echoes it.
- Constants in `ui_md.c`: `IMG_BUDGET` 192 KB (sum of `w*h/2` of uploaded images per widget), `IMG_MAX_H` 480, prefetch margin one view height.
- Model (`md_doc.c`): today an image span becomes dim alt text in brackets (`UI_MD_ALT`, `md_internal.h:20`; brackets generated in `md_layout.c`). Keep that, and also record each image in a new `ui_md_img { uint32_t run_first, run_count; char *src; char *alt; }` list in `ui_md_doc` (src copied from md4c's `MD_SPAN_IMG_DETAIL`).
- Layout (`md_layout.c`): an image with a picture set is a box of its own line(s): the line breaks before and after it, the box is `w x h` at the left of the block's text area; with a link around it, the box is a link box (clickable, Tab focus). Without a picture it lays out as today (`[alt]`). The layout gets the per-image sizes from the caller (an array, `w = 0` for none), so it stays pure.
- Card side: the UI backend has no image calls today (`sdk/ui/ui_backend.h`: windows, draw, menus, clipboard; `ui_image.c` never uploads). Add `uib_image_alloc`, `uib_image_free`, `uib_upload` (the WM backend `ui_backend_wm.c` calls `wm_image_alloc`, `wm_image_free`, `wm_upload`; the test fake records them). Drawing uses `ui_draw_image` (`ui.h:361`), clipped to the view.
- `UI_LOST` (`ui.h:219`): the widget uploads its kept FVB copies again into new slots. Widget destroyed or page changed: slots freed, copies freed.
- Narrower view: images keep their size and are clipped at the text area's right edge.

## Steps
1. Model: `ui_md_img` in `md_doc.c` + `test_ui_md_doc.c` cases (src, alt, a linked image, two images in one paragraph, an image in a table cell keeps alt only, see Open).
2. Layout: image boxes from a sizes array + `test_ui_md_layout.c` (line breaks around a box, box height in the page height, link box over a linked image, `[alt]` when size 0).
3. Backend calls (`ui_backend.h`, `ui_backend_wm.c`, the fake in `sdk/ui/test/`).
4. Widget (`ui_md.c`): requests (prefetch margin, once per image per page, also after scroll and resize), `ui_md_set_image`/`ui_md_image_failed`, budget, upload, relayout keeping the top block (`relayout`, `ui_md.c` ~line 140), paint, `UI_LOST`, free on `set_text` and destroy. Tests in `test_ui_md.c` with the fake backend.
5. Docs: `doc/developer/gui/ui-md.md`: an Images section (the event, the two calls, the budget, the box, `[alt]` rules, a short example); `doc/developer/gui/ui.md`'s event list gets `UI_IMAGE`. Code map lines in `markdown.md`.

## Tests (host, fake backend)
- A page with three images, only the first in view: one `UI_IMAGE` (index, src, alt, `max_w` = text width, `max_h` 480); scrolling down sends the next ones, each once.
- Answer during the callback and answer later: both upload once and relayout; the view's top block stays where it was.
- `ui_md_image_failed`: `[alt]` stays; a second answer for the same index: EINVAL.
- A stale answer after `ui_md_set_text`: returns 0, uploads nothing.
- Budget: images totaling more than 192 KB: the one that crosses gets ENOSPC and stays `[alt]`; an upload the fake refuses does the same.
- Not an FVB (bad magic): EINVAL.
- Linked image: a click inside the box sends `UI_LINK` with the link's target.
- `UI_LOST`: every image uploaded again, same sizes.
- Narrow view after load: no new request, drawing clipped (the fake's draw list stays inside the view).
- `ui_md_set_text` and destroy: every slot freed.

## Open
- Images inside table cells keep `[alt]` (a cell's height from an image is not worth it now). Provisional, OPEN_QUESTIONS "Images (17.6)".
