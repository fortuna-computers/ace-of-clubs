# Inactive link color (18.11.3a, 18.11.3b)

## Goal
Links a program won't follow (in `wiki`: red links, Category:, Special:, Help:, ... — its
`WIKI_LINK_SKIP` links) are drawn in another color than the links it follows. Decisions and
reasons: `modules/apps/document.md`, "Inactive link color (18.11.3)". Background: since
9f69f997, File: links (pictures) open in the web browser and are not inactive.

## Decisions (what the code needs beyond the entry)
- `sdk/ui/ui_view.h`, after `ui_view_set_theme`:
  ```c
  // Says whether the program follows a link (target as written). See ui_view_set_link_check.
  typedef bool (*ui_view_link_check)(const char *target, void *user);
  // The view asks active() once per link of each page it shows (on the UI thread, before the
  // page is first drawn; for ui_view_set_* and ui_view_load_* pages alike) and draws the links
  // it answers false for in the theme's link_off color (UI_COLOR_TEXT_DISABLED without a theme).
  // They stay underlined, Tab stops, and still send UI_LINK. Setting it asks again for the shown
  // page and redraws; NULL: every link is active (the default). 0, or -1 and EINVAL (not a ui_view).
  int ui_view_set_link_check(ui_widget *w, ui_view_link_check active, void *user);
  ```
- `ui_text_theme` gets `int link_off;` (palette index 0-15) after `link` in the color list of
  `sdk/ui/ui_theme.h:18`. Key `link_off` in `[text]`; compiled default 5
  (`sdk/ui/ui_texttheme.c:31` `defaults()`); `ui_theme_format` writes it after `link`.
- Built-in files `programs/etc/textthemes/*.conf`: `link_off = 5` in light and dark, `2` in green
  (each one's `dim`), after `link`; the header comment needs no change.
- The UI library is compiled into each program (`ACE_UI` sources), so there is no export list to
  update. A program built before this reads a `link_off` line as an unknown key (logged, skipped).
- If the per-link flag array can't be allocated, every link counts as active and the failure
  is logged (`ui__fail`-style message naming `ui_view_set_link_check` or the install).

## Steps

### 18.11.3a SDK (view + theme), Effort S-M
1. `ui_theme.h`/`ui_texttheme.c`: the field, the key in `set_key`'s table (`ui_texttheme.c:83`),
   the default, `ui_theme_format`. Built-in `.conf` files as above.
2. `view_theme.c`: `ui__view_style_color` stays per style; add a helper (e.g.
   `ui__view_link_color(const ui_text_theme *t, bool active)`) or extend the color choice in
   `paint_frag_at` (`ui_view.c:~477`): for a frag with `UI_VIEW_LINK` whose `f->link` is marked
   inactive, use `t->link_off` (themed) or `ui_color(UI_COLOR_TEXT_DISABLED)` (not themed). The
   underline in `draw_lines` uses the same `fg`, so it follows.
3. `ui_view.c`: in `struct md` (`ui_view.c:46`) keep `check`, `check_user` and a `bool *link_off`
   (one per `m->doc.nlinks`). Fill it in `install_laid` (`ui_view.c:1329`, the one place both the
   synchronous `install` and the worker's `UI_LOADED` path at `:1569` go through) after `m->doc = d`,
   freeing the old array. `ui_view_set_link_check` stores the predicate, re-marks the shown page
   and invalidates. Free the array where the doc is freed (widget destruction too).
4. Theme dialog `view_themeedit.c:25`: a row `{ "Inactive link", offsetof(ui_text_theme, link_off), false }`
   after Link. With 11 keys, `PER_COL (NKEYS / COLS)` (`:37`) drops one: make it
   `(NKEYS + COLS - 1) / COLS` and check the layout at `:172-227` (rows and dialog height). Add an
   inactive link to the preview text and mark it with a link check on the preview view (raise
   `PREVIEW_LINES` (`:16`) only if the sample needs another line).
5. Host tests:
   - `sdk/ui/test/test_ui_theme.c`: parse `link_off = 9`; a theme without the key keeps 5;
     `ui_theme_format` writes `link_off` and parse(format(t)) round-trips.
   - `sdk/ui/test/test_ui_view_theme.c` (or `test_ui_view.c` on the fake backend): with a check
     that rejects targets starting with "x", a page `[a](ok) [b](xno)` draws "a" in `link` and
     "b" in `link_off` (themed), and in HIGHLIGHT / TEXT_DISABLED without a theme; a click on
     "b" still sends `UI_LINK`; setting the check after the page is shown re-marks it; NULL
     turns it off; EINVAL on a non-view widget; the check also applies to a `ui_view_load_html`
     page (after `UI_LOADED`, with the test's main loop, as the existing load tests do).
   - `test_ui_themedlg.c`, if it counts rows or keys: update.
6. Board: `BOARD_TEST_ARGS="mdview ui" make board-test` (theme files and the dialog are in the
   firmware); no new board test.
7. Docs: `doc/developer/gui/ui-view.md` (the function, under Functions, near the theme),
   `doc/developer/gui/ui-theme.md` (the key and field), `doc/user/text-themes.md` (the new key and
   dialog row). Code map in `modules/apps/document.md` only if a file is added.

### 18.11.3b wiki, Effort S
1. `programs/wm/wiki/wiki.c`: a `static bool link_active(const char *target, void *user)` that
   returns false for `WIKI_LINK_SKIP` (`wiki_classify_link`, `wiki_api.c:~515`) and true for
   everything else, including "Load section" placeholders (`wiki_sections_link(target) >= 0`)
   — check those first, as `on_link` does (`wiki.c:~1410`). Call
   `ui_view_set_link_check(app.view, link_active, NULL)` once after the view is made (near
   `wiki.c:1744`).
2. Host test: nothing new in `test_wiki_api.c` unless a helper is added there (the classifier is
   covered). Board: `BOARD_TEST_ARGS="wiki" make board-test`.
3. Docs: `doc/user/apps/gui/wiki.md`, the Article bullet: links that say "Not followed" are drawn
   in the theme's inactive link color.

## Open
- The web browser could mark links it can't follow (`javascript:`, unknown schemes) the same way:
  not planned.
