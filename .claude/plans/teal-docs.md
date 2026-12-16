# Plan: Teal in the documentation (5.4c, 5.4d)

## Goal
Anyone reading the docs, on GitHub or in the Help app on the Ace (offline), learns that Teal
exists, where it fits, and how to write it: a cheatsheet of our own, upstream's tutorial, and
pointers from every page where Lua is offered.

Needs 5.4a2 (`tl` and its page `doc/user/apps/posix/tl.md`). 5.4b1/b2 add the "Teal:" line
to each module page themselves. 5.4c is doc-only (no DEV lock, `git add doc .claude TASKS.md`).
5.4d also changes `test/examples/check.py`, so it is a DEVELOP item (DEV lock, `make test`,
`make examples-test`). Both follow `.claude/DOCUMENTATION.md`: read it first.

## Decisions
interpreter.md "Teal (5.4)" (Docs bullet). Also:
- Upstream's tutorial: `docs/tutorial.md` from the **same tag** as the vendored `tl.lua`
  (the tag is in interpreter.md "Now", written by 5.4a1). Copied into
  `doc/developer/lua/teal/tutorial.md` unchanged except for (a) a first line
  `> From the Teal project (github.com/teal-language/tl, <tag>), MIT license; see LICENSE.`
  and (b) links to other upstream pages, which become plain text (we don't ship them). The
  license file goes next to it as `doc/developer/lua/teal/LICENSE.md` (upstream's
  `LICENSE`, as Markdown text). Upgrading `tl.lua` means recopying it (add that line to
  interpreter.md's Teal entry "Upgrading").
- Help reads `doc/` through `ui_md`. Check that the tutorial renders (code blocks, tables).
  Where `ui_md` lacks something the tutorial uses, list it in the commit message; don't
  change the file beyond (a) and (b).

## 5.4d: the cheatsheet (first)
New page `doc/developer/lua/teal.md`, about 150-250 lines, written for someone who knows Lua:
1. What Teal is, one paragraph; `tl run`, `tl check`, `tl gen` in three lines (link `tl.md`).
2. Syntax: annotations on locals, function signatures, returns; `integer` vs `number`;
   arrays `{T}`, maps `{K:V}`, tuples; `record` (fields, methods, `metamethod`), `enum`,
   `interface`, generics `<T>`, unions and `is`, casts `as`, `local`/`global` declarations,
   `type` aliases, nil handling.
3. Modules: a `.tl` module returning a record; requiring `.lua` code from Teal (a `.d.tl`
   beside it, or `local x = require "x" as ...`); the Ace's own `.d.tl` files in
   `/sys/lualib/` and Lua 5.5's additions (from `tl.md`).
4. An "Examples" section (the heading `make examples-test` looks for), with complete
   programs: a `posix` file read with error handling, a small `ui` window, a `game` skeleton
   (`game main.tl`, 5.4j; if 5.4j isn't done, say "coming").
5. The ten most common errors with their exact `tl` messages (taken from the vendored
   version: run the PC `tl` on small bad files) and the fix.
6. "More": the tutorial (`teal/tutorial.md`), the IDE's Teal support (`ide.md`).
7. Fence Teal code as `teal`; snippets that aren't whole programs as `teal fragment`.
8. `test/examples/check.py`: a block whose info string is exactly `teal`, under an Example(s)
   heading, is type-checked (not run) with the PC `tl` (`lua programs/teal/... check`, as
   `make teal-check` does; the Ace's `.d.tl` from `programs/lualib-decl/` and `lua55.d.tl`
   on its path). Update the docstring and `--self-test` with a good and a bad Teal fixture
   in `test/examples/fixtures/`. Skip `doc/developer/lua/teal/` (upstream's tutorial).
   Update DOCUMENTATION.md's "Examples" section to say `teal` blocks are checked.
Run `make test` and `make examples-test` (needs `source load-esp32.sh` in `kernel/`), commit.

## 5.4c: references everywhere
1. Copy the tutorial and license (Decisions above).
2. `doc/README.md`: a "Teal" node under "Lua modules" with the cheatsheet and the tutorial;
   the user tree lists `tl` next to `lua`.
3. `doc/developer/lua/README.md`: a Teal line and link.
4. `doc/developer/lua/tutorial.md`: a short closing section "Typed Lua: Teal" pointing to
   the cheatsheet.
5. `doc/user/apps/posix/lua.md`: "See also: `tl`".
6. `doc/game/lua.md` and `doc/game/overview.md`: games can be written in Teal (if 5.4j is
   done; else leave for 5.4j's plan, which also writes it).
7. `doc/user/apps/gui/ide.md`: written by 5.4e/f/g/i with their code. Here only check that it
   exists and links the cheatsheet.
8. Grep `doc/` for other pages that present Lua as *the* scripting language
   (`grep -rln "Lua" doc/ | grep -v developer/lua/manual`) and add a short Teal mention
   where a reader choosing a language would look. Not on every page that says "Lua".
9. `programs/README` (the `/sys` overview) is code-side: DEVELOP already added `tl` in 5.4a2.
Commit, TASKS.md rows 5.4c/5.4d to Part 2, delete this plan file.

## Tests
5.4d: `make examples-test` type-checks the cheatsheet's examples, and its `--self-test`
covers a good and a bad Teal block. By hand: open the cheatsheet and the
tutorial in Help on the board (`help`), add a COVERAGE "Checks by hand" line if nobody
does.

## Open
- None.

## Decided by Andre (2026-12-16)
Upstream's tutorial is **not** copied for now (v0.24.8's `docs/tutorial.md` is a 6-line stub; the real
one is ~25 files in `docs/src/`). Keep only the cheatsheet (`doc/developer/lua/teal.md`): 5.4c reduces to
links from every Lua page and `doc/README.md`'s tree, with the cheatsheet as target and a plain-text
pointer to upstream's site for the tutorial. Drop every "copy the tutorial" step above.
