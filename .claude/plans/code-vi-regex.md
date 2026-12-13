# Plan 9.2.19c4: vi regex search and :s

## Goal
Regular expressions in the code editor's vi mode: `/ ? n N` with regex, `* #`, and `:s/re/new/[g][i]`, `:%s/…`. The engine is neatvi's `regex.c`, vendored unchanged in `sdk/regex/`. Needs 9.2.19c3.

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (vi mode, regex). Defaults sheet agreed with Andre:
- Syntax: neatvi's (ERE: `+ ? | ( ) {}` without backslashes, `[...]`, `^ $`, `\<` `\>`), matching within one line, UTF-8 aware. Case-sensitive unless the `i` flag (`:s`) — no `\c`, no ignorecase option.
- `* #`: search `\<word\>` for the word under the cursor (word chars: a1's classes), forward/backward.
- `:s/re/new/[g][i]` on the cursor's line and `:%s/…` on all lines; any delimiter (the char after `s`); in `new`, `&` = the match, `\1`-`\9` groups, `\&` `\\` `\/` literal, `\n` not supported (a literal `n`). One undo step. Message "N substitutions on M lines" or "Pattern not found: re". No other ranges, no `c` flag, no `~`, no `:s` repeat. Empty `re` reuses the last search pattern.
- Outside vi mode find stays plain text (a `UI_CODE_REGEX` flag for `ui_code_find` is a possible later task).

## Steps
1. **Vendor.** Copy `programs/vi/regex.c` and `regex.h` (neatvi, ISC, upstream `cdc7612`; see `modules/apps/vi.md`) unchanged to `sdk/regex/`, with `README.ace` (source, version, license, "upstream unchanged", how symbols are renamed). Check first that `programs/vi`'s copy is unpatched: `git log -p programs/vi/regex.c` and `modules/apps/vi.md` (patches there are "marked": grep the file for `ace`). If it carries a patch, vendor the upstream file and note it.
2. **Rename.** neatvi's API uses POSIX names with its own types (`regex.h`: `regcomp(regex_t *, char *, int)`), which would clash with newlib's/musl's. Add `sdk/regex/ace_regex.h`, forced with `-include` on these two files only, defining `regcomp ace_re_comp`, `regexec ace_re_exec`, `regerror ace_re_error`, `regfree ace_re_free`, `regex_t ace_re_t`, `regmatch_t ace_re_match_t` and the `REG_*` macros as they are (check the header for every exported name; nm the object for leftovers). Widget code includes `ace_regex.h` + `regex.h`.
   Per-file `-include`: CMake `set_source_files_properties(... COMPILE_OPTIONS ...)` in `sdk/ace-program.cmake` and `kernel/main/rom.cmake`'s program rule; ace.mk: a pattern rule for `sdk/regex/%.o`. If per-file flags are awkward in rom.cmake, use a tiny wrapper `sdk/regex/ace_regex.c` that does `#include "ace_regex.h"` then `#include "regex.c"`, and compile only the wrapper (simplest: prefer it).
3. `ACE_UI_CODE` adds `sdk/regex/` (both build files); `-I sdk/regex` for the widget only.
4. **Engine.** `code_vi_search.c`: compile with `REG_EXTENDED` (+ `REG_ICASE` for `i`), search line by line from the cursor with `REG_NOTBOL` when starting mid-line, wrap with c1's messages; `* #`; `:s` parsing and replacement (build each new line, replace through a1 in one group). Invalid pattern: message from `regerror`.
5. Switch c1's plain `/` to this; `n N` reuse the last compiled pattern.
6. Host test build: `test_code_vi` links `sdk/regex/ace_regex.c`. Code map; `modules/apps/vi.md` gets a one-line note that `sdk/regex/` holds a second copy (a later task may make `/sys/vi` use it).

## Tests (host, extend `test_code_vi.c`)
`/fo+<cr>`, `/a|b`, `/\<is\>` doesn't stop in `this`, `/^x` only at line start (also when searching from mid-line), `/x$`, `/é.` (UTF-8), `/[` invalid → message, `?` backward wrap, `n N` after `?`; `*` on `foo` skips `foobar`, `#`; `:s/a/b/` first only, `/g` all, `/i`, `:%s/([a-z]+)=/\1 = /g` (groups; neatvi has no `\w`), `&` in new, `\&` literal, `:s#a/b#c#` delimiter, empty pattern reuses last search, count message, not found message, one `u` undoes a `:%s` over many lines, `.` doesn't repeat `:s` (vim does `&`; we don't).

## Open
- Two copies of neatvi's regex (`programs/vi`, `sdk/regex`) until `/sys/vi` uses the SDK one; no `\c`/ignorecase; no `:s` ranges beyond `%`.
