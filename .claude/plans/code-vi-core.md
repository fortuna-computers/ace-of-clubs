# Plan 9.2.19c1: vi engine core (pure)

## Goal
A pure vi engine over the a1 buffer: keys in, buffer edits and cursor/mode changes out. Core motions, operators, counts, visual, insert and replace modes, undo, plain search. No widget code (c3 connects it), host tests only. Needs 9.2.19a1 (a2 for the shared find/word code it uses, so start after a2).

## Decisions
`modules/apps/code-editor.md`, "Code editor (9.2.19)" (vi mode). Defaults sheet agreed with Andre:
- Starts in normal mode. Each normal-mode command, and each insert or replace session (`i…Esc`, `R…Esc`), is one undo step (a1 groups).
- One unnamed register; yanks and deletes also go to the clipboard and `p`/`P` take the clipboard if another program changed it since (c3 does the clipboard part; the engine calls hooks).
- Normal/visual: the cursor is on a character, never past the last one (except on an empty line).
- Insert mode keeps arrows, Home/End, PgUp/PgDn (the widget's keys); Ctrl+Z/Y act as `u`/Ctrl-R in every mode.

## Scope of c1
Motions (with counts): `h j k l` (and arrows), `w b e W B E`, `0 ^ $`, `gg G` (`5G`), `{count}` prefix, Ctrl-D/U (half page), Ctrl-F/B (page; the page size comes from the host). Operators `d c y` with any motion (linewise for `j k G gg`), `dd cc yy`, `>> <<` and `>`/`<` with a motion, `x X D C J r{c} s S o O i a I A p P u` Ctrl-R. Visual `v` (charwise) and `V` (linewise) with the motions and `d y c > < x`, `o` to swap ends, Esc. Replace mode `R` (Backspace restores the original characters typed over; Esc ends). Search `/ ? n N` through `code_buf_find` (plain text, case-sensitive; c4 switches it to regex), wrapping with the message "search hit BOTTOM, continuing at TOP" / "search hit TOP, continuing at BOTTOM", "Pattern not found: x". Command line `:` collected and passed to the host (c3 decides what runs); `:<number>` handled here (go to line).
Left for c2: `.`, text objects, `f t F T ; ,`, `%`. For c4: regex, `* #`, `:s`.

## Interface (`sdk/ui/code/code_vi.h`, private)
```c
typedef enum { CODE_VI_NORMAL, CODE_VI_INSERT, CODE_VI_REPLACE, CODE_VI_VISUAL,
               CODE_VI_VISUAL_LINE, CODE_VI_PENDING /* operator or count typed */,
               CODE_VI_CMDLINE } code_vi_mode;
typedef struct {
    // set by the host
    code_buf *buf;
    int page_rows;                                  // for Ctrl-D/U/F/B
    void (*yank)(void *u, const char *text, bool linewise);   // register → clipboard
    char *(*paste)(void *u, bool *linewise);        // NULL: use the register
    void (*command)(void *u, const char *cmd);      // ':' line other than :<n>
    void *user;
    // read by the host after each key
    ui_code_pos cursor, anchor;                     // anchor == cursor: no visual selection
    code_vi_mode mode;
    char cmdline[256];  int cmd_cursor;             // ":wq", "/foo"; "" when none
    char message[80];                               // "" when none
    bool changed;                                   // the buffer changed by this key
} code_vi;
void code_vi_init(code_vi *v);
void code_vi_free(code_vi *v);
// One key: hid + mods + ch as in ui_key. Returns 1 consumed, 0 not (the host's own
// keys in insert mode: arrows, PgUp...), so the host handles it.
int code_vi_key(code_vi *v, int hid, unsigned mods, uint32_t ch);
```
Keys that only make sense in a GUI (Ctrl+Tab) return 0. Esc in normal mode with nothing pending is consumed (cancels; no bell) so the host never passes it to a dialog.

## Steps
1. `sdk/ui/code/code_vi.c` (+ `code_vi_motion.c` if it passes ~800 lines): a command parser state machine: `[count] [operator [count]] motion | command`, a motion function table `{key, fn, linewise, inclusive}` (Representation: fold the rules into the table), operators as functions over a range.
2. vi word classes for `w b e`: word chars, punctuation, blanks (as vim); `W B E`: non-blank runs. Line end and empty lines as vim (`w` stops at an empty line).
3. Goal column for `j k` (cells, `$` sets "end of line" goal).
4. `:` and `/` editing: printable keys append at `cmd_cursor`, Left/Right, Backspace (on an empty line leaves to normal), Esc cancels, Enter runs.
5. Undo grouping via a1's `code_buf_group_begin/end` per command and per insert session; `u`/Ctrl-R via `code_buf_undo/redo`.
6. Code map in `modules/apps/code-editor.md`.

## Tests (host, `sdk/ui/test/test_code_vi.c`; links `code_buf.c`, `code_vi*.c`, `ui_utf8.c`)
A helper `run(text, keys, expect_text, expect_cursor)` with keys as a string (`"d2w"`, `<esc>` for special keys). Cases: each motion with and without count; `w` across punctuation and line ends; `e` at a word end; `$` then `j` keeps end-of-line; `dw` at the last word of a line doesn't join lines; `cw` on a word acts as `ce` (vim); `dd` on the last line; `3dd` past the end deletes what exists; `yyP`, `p` linewise vs charwise; `J` with leading whitespace; `x` count past line end; `r` with count; `o`/`O` auto-indent (copy the line's indent); `>>` with spaces and tab settings (from the host's tab settings: add `tab_width`/`spaces` fields); visual `v` over lines then `d`; `V` `>`; `R` typing then Backspace restores, Esc, one `u` undoes all; `u` after `i…Esc` undoes the whole session; Ctrl-R; `/foo<cr>` `n` `N` and wrap message; not found message; `:12<cr>`; `:w` calls the command hook with `"w"`; Esc in normal consumed; insert-mode arrows return 0; multibyte text (`é`) with `l`, `x`, `r`.

## Open
- vim-isms chosen where vi and vim differ (`cw` as `ce`, `w` stopping at empty lines): note them in OPEN_QUESTIONS.
