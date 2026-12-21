# Plan 18.11.2: big articles in wiki ("the answer is not JSON")

## Goal
Opening "United States" in `wiki` (whole-article mode) shows "the answer is not JSON". Make the
error say what really failed, then make such an article open anyway.

## Decisions
wiki.md "Articles too big to open whole (18.11.2)".

## Facts (checked)
- `programs/wm/wiki/wiki.c:893` `got_article`: `fetch_failed` checks only the status, never
  `r->truncated`. The fetcher cuts at `FETCH_MAX` 4 MB (`:46`, `:1740`), and a cut body is then
  parsed as JSON.
- `wiki_api.c:200` `read_parse`: `cJSON_ParseWithLengthOpts` returning NULL always becomes
  "the answer is not JSON" (also at `:305`, `:371`, `:430`), even when cJSON ran out of memory
  (a 2-4 MB article needs that much again for the parsed copy).
- Section mode exists (`app.opts.sections`, `load()` at `:693`: `TAG_OUTLINE`). It fetches the
  outline and the lead, then one section at a time (`doc/user/apps/gui/wiki.md:74-83`).

## Steps
1. Honest errors. In `got_article`: when `r->truncated`, the error is "the article is over 4
   MB". In `read_parse` (and the three other parse sites): set `errno = 0` before the parse.
   On NULL, use "out of memory" when `errno == ENOMEM`, else "the answer is not JSON (byte N of
   M)", where N comes from `cJSON_GetErrorPtr()`. Return distinct codes (e.g. `-3` too big or
   no memory) so the caller can tell them apart. Log one stderr line with the title, the
   length and the reason.
2. Reproduce on the board: `make flash`, open "United States" in whole mode, read the new error
   and the `wiki:` timing line. If it is neither too big nor out of memory (a real non-JSON
   answer): stop and report to Andre with the first bytes of the body logged.
3. Fallback: on "too big" or "out of memory" for a whole-article fetch, load the same entry by
   sections: the same path as `load()` with `by_sections` forced for this one load (a flag on
   the tab or a parameter, not a change to the options). The status line says
   `"TITLE" is too big to open whole: loading it section by section`. Do not retry more than
   once (if the outline fails too, show its error).
4. Free the failed body before refetching (`http_fetch_result` handling as in the existing
   error paths) so the retry has the memory.

## Tests
- Host, `programs/wm/wiki/test/test_wiki_api.c`: a cut JSON body gives "not JSON (byte N of
  M)". A parse with allocation failure (cJSON hooks returning NULL after k allocations, via
  `cJSON_InitHooks`) gives "out of memory" and the distinct code. The current "not JSON" test
  (`:88`) still passes.
- Board: by hand, "United States" opens by sections with the status line (add to `COVERAGE.md`
  "Checks by hand": it needs Wi-Fi and Wikipedia's live size). If wiki's board test fetches
  live articles, add "United States" there instead.

## Docs
`doc/user/apps/gui/wiki.md`: the errors list and the automatic switch to section mode for
articles too big to open whole.
