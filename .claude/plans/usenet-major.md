# Plan 17.20f: major hierarchies first in Usenet > Subscribe

## Goal
The top level of the Subscribe tree lists the major hierarchies first (in a set order), then a
separator row, then every other hierarchy alphabetically, as now. Which hierarchies are major is
the `[usenet] major` key, with a default.

## Decisions
See `modules/apps/usenet.md` "Usenet major hierarchies (17.20f)". What the code needs beyond it:
- Default: `#define USENET_DEFAULT_MAJOR "comp humanities misc news rec sci soc talk alt"` in
  `usenet_conf.h`; `#define GLIST_MAJOR_MAX 16` in `grouplist.h`.
- `usenet_conf_t` gets `char major[256]`. `usenet_conf_load` fills it with
  `ace_config_get("usenet", "major", USENET_DEFAULT_MAJOR, ...)`; a key that is set but empty
  stays "" (`ace_config_get` returns the default only when the key is not set,
  `sdk/include/ace/config.h:28`). `usenet_conf_save` does **not** write `major` (Options has no
  field for it; writing it would freeze the default into `system.conf`).
- Pure, in `grouplist.[ch]` (host-tested):
  ```c
  // Splits a [usenet] major value (names separated by spaces and/or commas) into out, in order,
  // without repeats. A name with a '.', or one glist_add would skip, is left out with a line on
  // stderr naming it; past GLIST_MAJOR_MAX names the rest are left out with one line. The number kept.
  int glist_parse_major(const char *val, char out[][GLIST_NAME_MAX], int max);

  // Reorders the top-level children c[0..n) in place: those named in major come first, in
  // major's order; the others keep their (alphabetical) order after them. Returns how many are major.
  size_t glist_order_major(glist_child_t *c, size_t n, char major[][GLIST_NAME_MAX], int nmajor);
  ```
  Matching is exact (`len == strlen(major[i]) && memcmp`), case-sensitive.
- `usenet_sub_run` gets one more parameter, `const char *major` (the raw key value), passed by
  `usenet.c:588` from `app.conf.major`. The dialog parses it once per run.
- Separator row: text `----------`, tree data `-1`. `node_of` (`usenet_sub.c:36`) already returns
  NULL for it, so `update_toggle` disables the button, `on_activate` and `toggle_selected` do
  nothing, and `open_all` skips it. No `ui_tree` change.

## Steps
1. `grouplist.[ch]`: `GLIST_MAJOR_MAX`, `glist_parse_major`, `glist_order_major`.
2. `test/test_grouplist.c`: the tests below.
3. `usenet_conf.[ch]`: the `major` field and its load (not saved).
4. `usenet_sub.c`: for the top level only (`add_children(NULL, "", 0)` in `fill_tree`), collect
   the children with `glist_children` into a growing array (the callback only copies; the top
   level has a few hundred entries), call `glist_order_major`, then add the major ones with
   `add_node`, the separator when both the major count and the rest are non-zero, then the rest.
   Branches below the top keep calling `glist_children` with `add_node` directly. With the filter,
   the same: only children that match are collected, so a major hierarchy the filter hides, or
   one the server lacks, is simply absent.
5. `usenet_sub.h`, `usenet.c`: the new parameter.
6. Docs: `doc/user/apps/gui/usenet.md`: the "Subscribing" section (major ones first, the line,
   the rest) and the settings sentence that lists the `[usenet]` keys (add `major`: its format,
   default, empty = no major section, how to set it with `config set usenet.major "..."`).
7. Code map in `modules/apps/usenet.md`: the `grouplist.[ch]` line adds "major hierarchies
   (17.20f)".
8. `COVERAGE.md`: in the "Usenet against a real server" hand check, add: the top level shows
   comp, humanities, misc, news, rec, sci, soc, talk, alt, then `----------`, then the rest;
   the separator cannot be subscribed; `config set usenet.major "de comp"` puts `de` first.

## Tests (host, `test_grouplist.c`)
- Parse: default string gives 9 names in order; commas, several spaces, leading/trailing blanks;
  `""` and `"  , "` give 0; a repeat is kept once; `comp.lang` and `a:b` are dropped (the others
  kept); 17 names keep 16.
- Order: a list with `alt`, `aaa`, `comp`, `de`, `rec`, `zz` and major `comp rec alt` gives
  `comp rec alt` then `aaa de zz`, returns 3; major naming a hierarchy not in the list is skipped;
  no major names returns 0 and leaves the order alone; all children major returns n; `compx` is
  not matched by `comp` (exact length).
- With the filter: collect with `glist_children` and filter `lang`, then order: only matching
  hierarchies, majors first.
- No board test: the Subscribe dialog is a menu item and the board has no key injection
  (`test/board/usenet.t:5`); the order is a hand check (step 8).

## Open
- Whether the main window's list of subscribed groups should also be ordered this way: not asked
  for; left alphabetical.
