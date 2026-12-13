# Plan 9.2.19c2: vi engine extras (pure)

## Goal
Add to the c1 engine (`sdk/ui/code/code_vi.c`): `.` repeat, text objects, `f t F T ; ,` and `%`. Pure, host tests only. Needs 9.2.19c1.

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (vi mode); c1's plan for the engine's shape (`code-vi-core.md` is deleted when c1 lands: read `code_vi.h` and the c1 commit message).

## Scope
- **`.`** repeats the last change with its count (a new count replaces it): operator + motion/text object (`dw`, `ci"`), `x X D C J r s S p P >> <<`, `o O i a I A` with the inserted text, `R` with its text, visual operators (repeat over the same size: same number of lines for `V`, same number of characters for one-line `v`, as vim). Record a change as the parsed command plus the inserted text (not raw keys): a struct `{count, op, motion/textobj, char arg, inserted text}`. Undo of a repeat is one step.
- **Text objects** (after an operator or in visual): `iw aw iW aW`, `i( a( ib ab`, `i[ a[`, `i{ a{ iB aB`, `i< a<`, `i" a" i' a' i\` a\``. Quotes look on the current line only (vim); brackets nest across lines. `aw` takes trailing blanks (leading if none follow). A count on bracket objects selects outer levels (`2di(`).
- **`f t F T ; ,`**: on the current line, with counts; `;`/`,` repeat the last one (`,` reversed); `t` repeated by `;` skips the adjacent match (vim's cpo behavior: pick vim's).
- **`%`**: to the matching bracket of the first `()[]{}` at or after the cursor on the line; reuse `code_brackets.c` (a2) with b's skip callback if the host gives one (a hook field in `code_vi`, NULL = no skipping). Inclusive motion for operators.

## Steps
1. Change record and replay in `code_vi.c`; feed the replay through the same operator functions (no key re-injection).
2. `code_vi_textobj.c`: text-object functions returning a range and linewise/charwise.
3. `f t F T ; ,` and `%` as motions in c1's motion table.
4. Code map line(s) in `modules/apps/code-editor.md`.

## Tests (host, extend `test_code_vi.c`)
`.`: `dw..`, `3.` after `dw`, `ciwfoo<esc>` then `w.`, `A;<esc>j.`, `>>.`, `xp` then `.` repeats only `p`, `.` after `u`, `.` after visual `d` on 2 lines; text objects: `diw` on blanks, `daw` at line end takes leading blank, `ci"` cursor before the first quote on the line (vim: finds the next pair), `di(` across lines, `2di(` outer, `da{` with nested, `ci(` on empty parens enters insert with nothing deleted, `vi"`; `f`/`t` with count, `;` `,` after `t`, `dt)`, `d%` from `(`, `%` from a non-bracket position finds the next bracket on the line, `%` with no match does nothing.

## Open
- Repeat of a visual operator by size, quotes on one line only, `t;` skipping: vim's behaviors, noted in OPEN_QUESTIONS.
