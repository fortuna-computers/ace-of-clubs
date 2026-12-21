# Plan 18.6.2: sh fd redirections (`2>`, `2>>`, `N>&M`)

## Goal
`sh` accepts the POSIX redirection forms for fds 0-2, so `weather 2>/sd/w.log` keeps a GUI
program's log and scripts can write errors with `echo msg >&2`. Today `2>f` is a word that
reaches the program as an argument (`weather` prints its usage line).

## Decisions
shell.md "sh fd redirections (18.6.2)" holds the syntax and its limits. What the code needs
on top of it:
- `SH_REDIR_MAX 8` (redirections per command), in `sh.h` next to `SH_WORDS_MAX`.
- Error texts (parse errors returned by `sh_parse`):
  - `"N>: only 0, 1 and 2 can be redirected"` with the real digit and operator (`3>`, `5<`, `4>>`);
  - `"syntax error: >& needs 0, 1 or 2"` (and `<&` the same way), for `>&-`, `>&file`, `>&3`;
  - `"too many redirections in one command"`;
  - the existing `"syntax error: > needs a file name"` / `< needs a file name` stay.
- Everything else (the data layout below, helper names) is DEVELOP's choice.

## Current code (checked)
- Lexer `programs/sh/sh/sh_parse.c:44-80` (`next_token`): operators `| & ; < >` and `>>`
  (`TOK_IN`, `TOK_OUT`, `TOK_APPEND`, line 6). A word stops at an operator, so today `2>f` is
  the word `2` followed by `>` `f`: `2` ends up as an argument.
- Parser `sh_parse.c:144-158`: one `in` and one `out`/`append` per command (`sh_cmd_t`,
  `programs/sh/sh/sh.h:24-30`); a second `>` silently replaces the first.
- Execution `programs/sh/sh/sh.c`: `expand_cmd` (~501) expands `in`/`out` with `expand_file`;
  `start_pipeline` (~568) opens them and calls `spawn_cmd(e, in, out, ...)` (~425), which
  issues `posix_spawn_file_actions_adddup2` for 0 and 1 only; stderr is always the shell's.
- **Trap:** our `adddup2` composes actions in order: `stdio[newfd] = fd <= 2 ? stdio[fd] : fd`
  (`kernel/proc/proc_spawn.c:71`). Issuing `adddup2(file, 1)` then `adddup2(1, 2)` makes stderr
  the file too. So the shell must compute the child's final three fds itself (as shell-side
  fds) and issue the actions so they cannot compose wrongly: e.g. resolve each source to a
  shell fd, then issue `adddup2(src, n)` only with `src` above 2 or equal to an untouched
  std fd; when a source is one of the shell's own 0-2 that an earlier action changed, `dup()`
  it first to a temporary fd (closed after spawn), or order the actions so the plain std fds
  come first. Cover it with the `2>&1 >f` test.
- Users of `cmd->in`/`cmd->out`: `assign` (sh.c ~532), the built-in check (~651), the
  empty-command check (~658), `test_sh.c:66-80`. All move to "has any redirection".
- Completion `programs/sh/sh/sh_complete.c:127-131`: a word after a redirection is a file
  name; check it still holds after `2>` (the previous non-blank is `>` there too).

## Steps
1. **Parse.** Replace `in`/`out`/`append` in `sh_cmd_t` with an ordered list of up to
   `SH_REDIR_MAX` redirections: target fd (0-2), kind (read file, write file, append file,
   duplicate), and the raw file word or the source fd. In the lexer, when a word is exactly
   one unquoted digit and the next character is `<` or `>` (no space), it becomes the fd of
   that redirection; recognise `>&` and `<&` followed by one digit. A digit token followed by
   anything else stays a word (`echo 2 >f`, `echo a2>f`, `echo "2">f` print their digit).
   Digits 3-9 give the "only 0, 1 and 2" error. The default fd is 0 for `<`/`<&`, 1 for
   `>`, `>>`, `>&`.
2. **Expand.** `expand_cmd` expands every file word (same `expand_file` rules: one non-empty
   word).
3. **Run.** In `start_pipeline`, per command: start from the pipe ends (`in`, `out`) and the
   shell's 2; apply the redirections left to right on that 3-entry table (open a file, or copy
   entry M into entry N); keep the empty-command refusal before any file opens
   (sh.c ~584); on an open failure, close what was opened and fail as today. Pass the table
   to `spawn_cmd` (now taking three fds), mind the trap above, close every opened file after
   the spawn.
4. **Built-ins and `NAME=value`:** refuse any redirection, with the existing messages.
5. **Completion:** confirm file completion after `2>`, `2>>`; fix if needed.
6. **Docs (same commit):**
   - `doc/user/apps/shell/sh.md`: the syntax table row (line 28) gets `2> file`, `2>> file`,
     `N>&M`, `>&2`, with one example each for a log file (`weather 2>/sd/w.log &`), both
     streams (`prog >out 2>&1`), a pipe (`prog 2>&1 | less`), a script error (`echo oops >&2`);
     a line on order (`>f 2>&1` vs `2>&1 >f`), on `>f 2>f` overwriting itself, on fds 0-2 only,
     and that built-ins can't be redirected (already there).
   - `.claude/modules/apps/shell.md` Open questions: drop `2>`, `2>&1` from the "not yet" line.
   - `doc/` pages that said `2>` is missing, if any (`grep -rn '2>' doc/`).
7. Delete this plan, move the TASKS.md row to TASKS_DONE.md.

## Tests
Host, `programs/sh/sh/test/test_sh.c` (`make test`):
- `a 2>e` -> one redirection fd 2, write, word `e`; `a 2>>e` append; `a 1>o 0<i`.
- `a >o 2>&1` and `a 2>&1 >o`: two redirections in that order; `a >&2` is fd 1 dup from 2;
  `a 0<&1`... dup for input.
- `echo 2 >f` -> words `echo 2`, out `f`; `echo a2>f` -> word `a2`; `echo "2">f` -> word `"2"`.
- Errors: `a 3>f`, `a 2>&3`, `a >&-`, `a >&f`, `a 2>` (needs a file name), nine redirections.
- The old cases in `test_pipes_and_redirections` adapted to the list.
- If the fd-table step (3) is a pure function, test it on the host too: `>f 2>&1` gives
  `{in, f, f}`, `2>&1 >f` gives `{in, f, out}`, `2>&1` in a pipe gives `{in, pipe, pipe}`.

Board, `test/board/sh.t` (after the `# --- redirections` block, line ~80):
- `ls /nosuch 2> e.txt; cat e.txt` -> the error line is in the file, nothing on the terminal.
- `ls /nosuch 2>> e.txt; wc -l < e.txt` -> 2.
- `ls /nosuch 2>&1 | wc -l` -> 1.
- `ls /nosuch f.txt > o.txt 2>&1; cat o.txt` -> both lines; `ls /nosuch f.txt 2>&1 > o.txt` ->
  error on the terminal, only `f.txt` in o.txt.
- `sh -c 'echo oops >&2' 2> e.txt; cat e.txt` -> `oops`.
- `echo 2 > d.txt; cat d.txt` -> `2`.
- `$! echo x 3> f` and `$! echo x >&-` -> `sh: ...` error, `? *`.
- `cd / 2> e.txt` -> the built-in refusal.
Board run: `run.py sh` (the file this changes); host-only parts need no board.

## Open
Nothing open.
