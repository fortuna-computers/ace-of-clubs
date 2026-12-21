# Plan 18.13.3: remove "Today" from the RSS reader

## Goal
Remove the "Today" row (the first row of the feed list, added by 18.13.1) and everything that
serves only it. Keep the date column format added with it.

## Decisions
rss.md "Today row removed (18.13.3)".

## Facts (checked)
- `programs/wm/rss/rss.c`: `MAX_TODAY` (`:52`), the `only_missing`, `today`, `tlist`,
  `ntoday` and `rebuilding` fields (`:77-81`), `feed_row_index` (`:153`, row 0 = Today),
  `show_today` (`:326`), the Today row added at `:590`, `select_today` (`:671`) and its uses
  (`:164-200`, `:597-616`, `:639-664`, `:743`, `:814`, `:1013-1016`, `:1065`).
  `ui_list_set_text(app.feedlist, i + 1, ...)` (`:260`) and `ui_list_select(app.feedlist, 1,
  ...)` (`:1303`) shift by one for the Today row.
- `programs/wm/rss/rss_page.[ch]`: `rss_today_ref`, `rss_today_items`, `today_cmp`
  (`rss_page.c:136-165`). The date format function in the same file stays.
- Host test: `programs/wm/rss/test/test_rss_page.c:130-148` (the Today block).
- Doc: `doc/user/apps/gui/rss.md:34` (the Feeds paragraph) and `:58` (Refresh with Today
  selected).

## Steps
1. Remove the Today row and its state from `rss.c`. Feed i becomes row i (drop the `+ 1` and
   `- 1` row offsets everywhere; grep for `+ 1`/`- 1` near `feedlist`). Check whether
   `only_missing` has another user; drop it if not. The start selection selects row 0.
2. Remove `rss_today_ref`, `rss_today_items` and `today_cmp` from `rss_page.[ch]` and their
   test block. Keep the date-format test.
3. Menu enabling (`:192`, `:200`) and Mark All Read work from `app.sel` alone.
4. `rss.md`'s Code map: drop Today from the descriptions if it is mentioned.

## Tests
- Host: `make test` (rss tests pass with the Today block removed).
- Board: `BOARD_TEST_ARGS="rss" make board-test`; check that `rss.t` does not select row 1
  expecting the first feed. Adjust it if it does.

## Docs
`doc/user/apps/gui/rss.md`: remove the Today text (`:34`, `:58`). The Feeds paragraph starts
with the feed list.
