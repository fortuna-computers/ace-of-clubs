# Shell

Built-in application: `sh`, in `/sys` (`programs/sh/sh/`). See [design.md](../../design.md) for the overview.

- It is an ordinary program: it talks to the terminal through its stdin/stdout, and starts programs with `posix_spawn` (no `fork`; DECISIONS 2026-12-05, "Own shell", "Program-facing spawn").
- `init` (process 1) starts it at boot on the serial terminal and starts a new one whenever it exits (task 3.7/3.8).
- Roadmap: [kshell](../kernel/kshell.md) first, then this shell on the serial terminal, then the same shell in an xterm-like GUI window.

## Usage

Syntax, built-ins, aliases, `.shrc`, `PS1`, `sh -c`, lookup and exit codes: `doc/user/apps/shell/sh.md` (and `.shrc` in `doc/user/configuration.md`). Aliases are `sh_alias.c`, host-tested in `test/test_alias.c`.

## Structure

Three steps per line, modeled on xv6's `sh.c`:
1. **Parse** (`sh_parse.c`): a tokenizer (words, `| < > >> & ;`, quotes, `#` comments) feeding a loop that builds a list of pipelines of commands (`sh_line_t` in `sh.h`). Words stay raw (quotes and `$` kept). Fixed limits: 512-byte lines, 32 words per command, 8 commands per pipeline, 8 pipelines per line.
2. **Expand** (`sh_expand.c`), right before a pipeline runs, so `X=1; hello $X` sees the new value: `'...'` literal, `"..."` with `$` and `\" \\ \$`, `\c` outside quotes; `$NAME`, `${NAME}`, `$?`; positional parameters `$0`-`$9`, `${10}`, `$#`, `$@`, `$*`. No splitting of values into more words, except `$@`/`$*` (one word per parameter; `"$*"` joins them with spaces); an unquoted word that expands to nothing is dropped, and `"$@"` with no parameters is no word. `sh_expand` returns zero or more words; `sh_expand_string` joins them for `NAME=value`.
3. **Run** (`sh.c`): built-ins (`cd`, `pwd`, `exit`, `shift`, `unset`, `set`, `jobs`, `kshell`, `alias`, `unalias`, in a table) inside the shell; `NAME=value` alone sets an environment variable; anything else is spawned. In an interactive sh each pipeline is a new process group (a non-interactive one, such as `sh -c`, keeps every command in its own group, so whoever stops it stops it all): the first command's spawn creates it (`POSIX_SPAWN_SETPGROUP`, 0), the rest join; pipes and `<`/`>` files are opened by the shell, given to the child with `adddup2`, and closed in the shell right after (or readers would never see end of file). A foreground pipeline gets the terminal (`tcsetpgrp(0, pgid)`) until the shell has waited for all of it; at the prompt no group has it (`tcsetpgrp(0, 0)`), so Ctrl-C stops nothing. `&` jobs are kept in a table of 8 and collected with `waitpid(-1, WNOHANG)` before each prompt.

`sh -c COMMAND [NAME [ARG...]]` (what `system()` runs) runs COMMAND line by line, non-interactively (no prompt, `.shrc` or job control), with NAME as `$0` and the ARGs as `$1`...; it exits with the last status. Any other argument is a usage error.

Lookup: a name with `/` is a path; otherwise the current directory first, then each `PATH` directory (DOS order), checked with `stat` (regular files only). Exit codes: 127 not found, 126 found but not runnable, 2 for syntax and usage errors.

The parser, expansion and prompt are plain C with host tests (`programs/sh/sh/test/test_sh.c`, `make test`).

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-05, Own shell.** The userland shell (3.2) is written by us, spawn-based, with a parser modeled on xv6's `sh.c`; no reused shell and no `fork`/`vfork` emulation. Why: real `fork` is impossible without per-process address translation; `vfork` + BusyBox `hush` would need a large permanent ABI (signals, `execve`, `waitpid`...) and a GPL dependency. `vfork` stays possible later.
- **2026-12-05, Shell v1 (task 3.2).** `sh` in `/sys`: every variable is in the environment (`NAME=value`, `unset`, `$NAME`, `${NAME}`, `$?`; no `export`); lines are read in the TTY's canonical mode (no history yet); a command name is looked up in the current directory first, then `PATH` (DOS order); defaults `PATH=/sys`, `PS1='\w$ '` (`\w`, `\$`, `\\`). Built-ins `cd`, `pwd`, `exit`, `unset`, `set` (lists the variables, until `env` exists), `jobs`. `stat` and `access` exported for the lookup. Why: the simplest shell that covers the task; history needs raw mode and termios exports later.
- **2026-12-05, sh line editor, Tab completion, Ctrl-L.** `sh` reads each line in raw mode with its own editor (`sh_edit.c`: cursor, Home/End, Delete, Ctrl-A/E/K/U, Up/Down history of 32 lines, Ctrl-L clears the screen, Ctrl-C drops the line, Ctrl-D exits) and puts the terminal back to line mode before running a command. Tab (`sh_complete.c`, policy apart from the editor): first word of a command completes built-ins and programs (current directory, then `PATH`), other words complete paths; a second Tab lists. kshell keeps its own editor (frozen). Why: the shell needs keys the canonical TTY hides; one editor serves history, Tab and Ctrl-L.
- **2026-12-18, sh lines wider than the screen (16.53).** The editor knows the terminal's width (sh reads `TIOCGWINSZ` on fd 0 at the start of each line, 80 when it fails) and tracks the row its cursor is on: Left/Right cross row boundaries, redraws start from the line's first row and clear to the end of the screen, and the deferred wrap of VT terminals is tracked, never forced: typing at the end sends exactly the typed bytes and a move to where the cursor already is sends nothing (16.54: 16.53's forced `\r\n` and no-op moves broke the board runner's echo check, which reads sh's output); Tab's match list uses the width too. Up/Down stay history (as bash). One column per UTF-8 character (wide characters and escape sequences in `PS1` not handled); a resize in the middle of a line may garble it until the next prompt. Why: Andre could not move Left past one row of a recalled long line; the width is cheap to read now that TTYs have sizes. **16.54:** plain echo again: the editor tracks the terminal's row and column and a deferred-wrap state (`pending`), sends no cursor move to where the cursor already is and no forced `\r\n`; from the pending end, Left/Right re-prints the last character to get back into that state. The board runner's echo check depends on it.
- **2026-12-05, Home directory is `/sd/home`.** init sets `HOME=/sd/home`; no `/home` mount (the root is virtual and lists only mounts). sh started in `/` (since 3.13, init starts sessions in `$HOME`: processes.md, "Sessions start in `$HOME` (3.13)"). Why: Andre's choice; no new fs code. With no card there is no home and `.shrc` is skipped.
- **2026-12-05, sh aliases.** POSIX-like: `alias NAME=TEXT`, `alias` (lists as re-usable commands), `alias NAME`, `unalias NAME...`/`-a`; textual expansion of each command's first word before parsing (text may hold `|`, `;`), nested but never self-recursive; shell-only (not inherited). Why: least surprise for bash/sh users; `alias ls='ls -l'` works.
- **2026-12-05, `.shrc` never locks the user out.** An interactive sh runs `$HOME/.shrc` line by line; failing lines are reported (`FILE:LINE`) and skipped; Ctrl-C on a command or `exit` skips the rest of the file (`exit` does not end sh); missing file silent. Why: init restarts a sh that ends, so an ending or hanging `.shrc` would loop with no way to a prompt.
- **2026-12-05, `sh -c` in POSIX form.** `sh -c COMMAND [NAME [ARG...]]`: NAME is `$0`, the ARGs `$1`...; positional parameters `$0`-`$9`, `${10}`, `$#`, `$@`, `$*`, `"$@"`, `"$*"`, and `shift [N]`. Other arguments to sh are a usage error (no `sh FILE` yet). A non-interactive sh does no job control: its pipelines stay in its own process group. Andre's choice (full form over a bare `sh -c CMD`).
- **2026-12-20, sh fd redirections (18.6.2).** POSIX forms for fds 0-2 only: an optional unquoted single digit right before `<`, `>`, `>>` (`2>f`, `2>>f`, `1>f`, `0<f`), and duplication `N>&M` / `N<&M` with M in 0-2 (`>&2` is `1>&2`); applied left to right after the pipe is set up, so `a >f 2>&1` sends both to f, `a 2>&1 >f` only stdout, `a 2>&1 | b` stderr into the pipe. Not supported (syntax errors): fds 3-9 (a child gets only 0-2), `>&-`, bash's `&>` and `>&file`. At most 8 per command. Built-ins and `NAME=value` still refuse every redirection. Why: least surprise for anyone who knows a Unix shell; `2>` keeps a GUI program's log (found on 18.14.1), `>&2` lets scripts write errors.
- **2026-12-21, One write per key in the line editor (18.7.2).** (Andre.) `sh_edit` collects everything one key (or `sh_edit_begin`) prints and hands it to `out` in one call. Why: `redraw()` cleared the line in one `write` and drew it in the next, so the GUI terminal painted the blank line between them (Backspace flicker); the UART and the WM terminal both gain. Not fixed in the terminal widget: it must paint what arrives. Plan: `sh-redraw-one-write.md`.

## Open questions

- [x] Default PATH: `/sys/sh:/sys/wm`, set by sh when missing; variables live in each process's environment (DECISIONS 2026-12-05).
- [x] Name of the full shell: `sh`.
- [x] Line editing with history, Tab completion, Ctrl-L (2026-12-05; `sh_edit.c`, `sh_complete.c`, DECISIONS). Open: `~` and `$VAR` completion, Ctrl-R search.
- [ ] `NAME=value cmd` (for one command only) and unexported shell variables: not supported.
- [ ] `&&`, `||`, scripts (`sh FILE`), `set --`: not yet. (`sh -c` and positional parameters: done, DECISIONS 2026-12-05.)
