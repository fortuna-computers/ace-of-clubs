# Shell

Built-in application: `sh`, in `/sys` (`programs/sh/`). See [design.md](../../design.md) for the overview.

- It is an ordinary program: it talks to the terminal through its stdin/stdout, and starts programs with `posix_spawn` (no `fork`; DECISIONS 2026-12-05, "Own shell", "Program-facing spawn").
- `init` (process 1) starts it at boot on the serial terminal and starts a new one whenever it exits (task 3.7/3.8).
- Roadmap: [kshell](../kernel/kshell.md) first, then this shell on the serial terminal, then the same shell in an xterm-like GUI window.

## Usage

    /> /sys/sh
    /$ NAME="Ace of Clubs"; hello $NAME | upper > /sd/out.txt
    /$ count 30 &
    [5]

| Syntax | |
|--------|--|
| `prog "a b" 'c d' e\ f` | quotes and `\` keep spaces; `"..."` expands `$`, `'...'` doesn't |
| `a \| b`, `< in`, `> out`, `>> log` | pipes (up to 8 commands) and redirections |
| `prog &`, `a; b` | background; one after another |
| `NAME=value`, `$NAME`, `${NAME}`, `$?` | variables (all in the environment); last exit code |
| `alias [NAME[=TEXT]...]`, `unalias NAME...` / `unalias -a` | aliases (see below) |
| `cd [DIR]`, `pwd`, `set`, `unset NAME...`, `jobs`, `exit [CODE]`, `kshell` (`ace_kshell()`: kshell takes the terminal; its `exit` comes back) | built-ins (can't be piped, redirected or backgrounded) |

Ctrl-C stops the foreground pipeline; at the prompt it does nothing. `exit` or Ctrl-D ends it, and init starts a new one. `PS1` is the prompt (`\w` current directory, `\$`, `\\`; default `\w$ `).

**Aliases** (`sh_alias.c`, host-tested in `test/test_alias.c`): before a line is parsed, the first word of each command (line start, after `|`, `;`, `&`) that is an unquoted alias name is replaced by the alias's text, which is expanded again; an alias being expanded is not expanded inside itself (`alias ls='ls -l'`). Names: letters, digits, `_ . -`; 32 aliases; kept only in the shell. `alias` prints them as `alias NAME='TEXT'`.

**Start file**: an interactive sh runs `$HOME/.shrc` (init sets `HOME=/sd/home`) line by line before the first prompt. It must never lock the user out (init restarts a sh that exits, so an ending `.shrc` would loop): errors are reported as `sh: FILE:LINE: ...` and the next line runs; a Ctrl-C'd command (exit 130) or `exit` skips the rest of the file; a missing file or `$HOME` is silent.

## Structure

Three steps per line, modeled on xv6's `sh.c`:
1. **Parse** (`sh_parse.c`): a tokenizer (words, `| < > >> & ;`, quotes, `#` comments) feeding a loop that builds a list of pipelines of commands (`sh_line_t` in `sh.h`). Words stay raw (quotes and `$` kept). Fixed limits: 512-byte lines, 32 words per command, 8 commands per pipeline, 8 pipelines per line.
2. **Expand** (`sh_expand.c`), right before a pipeline runs, so `X=1; hello $X` sees the new value: `'...'` literal, `"..."` with `$` and `\" \\ \$`, `\c` outside quotes; `$NAME`, `${NAME}`, `$?`; positional parameters `$0`-`$9`, `${10}`, `$#`, `$@`, `$*`. No splitting of values into more words, except `$@`/`$*` (one word per parameter; `"$*"` joins them with spaces); an unquoted word that expands to nothing is dropped, and `"$@"` with no parameters is no word. `sh_expand` returns zero or more words; `sh_expand_string` joins them for `NAME=value`.
3. **Run** (`sh.c`): built-ins (`cd`, `pwd`, `exit`, `shift`, `unset`, `set`, `jobs`, `kshell`, `alias`, `unalias`, in a table) inside the shell; `NAME=value` alone sets an environment variable; anything else is spawned. In an interactive sh each pipeline is a new process group (a non-interactive one, such as `sh -c`, keeps every command in its own group, so whoever stops it stops it all): the first command's spawn creates it (`POSIX_SPAWN_SETPGROUP`, 0), the rest join; pipes and `<`/`>` files are opened by the shell, given to the child with `adddup2`, and closed in the shell right after (or readers would never see end of file). A foreground pipeline gets the terminal (`tcsetpgrp(0, pgid)`) until the shell has waited for all of it; at the prompt no group has it (`tcsetpgrp(0, 0)`), so Ctrl-C stops nothing. `&` jobs are kept in a table of 8 and collected with `waitpid(-1, WNOHANG)` before each prompt.

`sh -c COMMAND [NAME [ARG...]]` (what `system()` runs) runs COMMAND line by line, non-interactively (no prompt, `.shrc` or job control), with NAME as `$0` and the ARGs as `$1`...; it exits with the last status. Any other argument is a usage error.

Lookup: a name with `/` is a path; otherwise the current directory first, then each `PATH` directory (DOS order), checked with `stat` (regular files only). Exit codes: 127 not found, 126 found but not runnable, 2 for syntax and usage errors.

The parser, expansion and prompt are plain C with host tests (`programs/sh/test/test_sh.c`, `make test`).

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-05, Own shell.** The userland shell (3.2) is written by us, spawn-based, with a parser modeled on xv6's `sh.c`; no reused shell and no `fork`/`vfork` emulation. Why: real `fork` is impossible without per-process address translation; `vfork` + BusyBox `hush` would need a large permanent ABI (signals, `execve`, `waitpid`...) and a GPL dependency. `vfork` stays possible later.
- **2026-12-05, Shell v1 (task 3.2).** `sh` in `/sys`: every variable is in the environment (`NAME=value`, `unset`, `$NAME`, `${NAME}`, `$?`; no `export`); lines are read in the TTY's canonical mode (no history yet); a command name is looked up in the current directory first, then `PATH` (DOS order); defaults `PATH=/sys`, `PS1='\w$ '` (`\w`, `\$`, `\\`). Built-ins `cd`, `pwd`, `exit`, `unset`, `set` (lists the variables, until `env` exists), `jobs`. `stat` and `access` exported for the lookup. Why: the simplest shell that covers the task; history needs raw mode and termios exports later.
- **2026-12-05, sh line editor, Tab completion, Ctrl-L.** `sh` reads each line in raw mode with its own editor (`sh_edit.c`: cursor, Home/End, Delete, Ctrl-A/E/K/U, Up/Down history of 32 lines, Ctrl-L clears the screen, Ctrl-C drops the line, Ctrl-D exits) and puts the terminal back to line mode before running a command. Tab (`sh_complete.c`, policy apart from the editor): first word of a command completes built-ins and programs (current directory, then `PATH`), other words complete paths; a second Tab lists. kshell keeps its own editor (frozen). Why: the shell needs keys the canonical TTY hides; one editor serves history, Tab and Ctrl-L.
- **2026-12-05, Home directory is `/sd/home`.** init sets `HOME=/sd/home`; no `/home` mount (the root is virtual and lists only mounts). sh started in `/` (since 3.13, init starts sessions in `$HOME`: processes.md, "Sessions start in `$HOME` (3.13)"). Why: Andre's choice; no new fs code. With no card there is no home and `.shrc` is skipped.
- **2026-12-05, sh aliases.** POSIX-like: `alias NAME=TEXT`, `alias` (lists as re-usable commands), `alias NAME`, `unalias NAME...`/`-a`; textual expansion of each command's first word before parsing (text may hold `|`, `;`), nested but never self-recursive; shell-only (not inherited). Why: least surprise for bash/sh users; `alias ls='ls -l'` works.
- **2026-12-05, `.shrc` never locks the user out.** An interactive sh runs `$HOME/.shrc` line by line; failing lines are reported (`FILE:LINE`) and skipped; Ctrl-C on a command or `exit` skips the rest of the file (`exit` does not end sh); missing file silent. Why: init restarts a sh that ends, so an ending or hanging `.shrc` would loop with no way to a prompt.
- **2026-12-05, `sh -c` in POSIX form.** `sh -c COMMAND [NAME [ARG...]]`: NAME is `$0`, the ARGs `$1`...; positional parameters `$0`-`$9`, `${10}`, `$#`, `$@`, `$*`, `"$@"`, `"$*"`, and `shift [N]`. Other arguments to sh are a usage error (no `sh FILE` yet). A non-interactive sh does no job control: its pipelines stay in its own process group. Andre's choice (full form over a bare `sh -c CMD`).

## Open questions

- [x] Default PATH: `/sys`, set by sh when missing; variables live in each process's environment (DECISIONS 2026-12-05).
- [x] Name of the full shell: `sh`.
- [x] Line editing with history, Tab completion, Ctrl-L (2026-12-05; `sh_edit.c`, `sh_complete.c`, DECISIONS). Open: lines wider than the screen, `~` and `$VAR` completion, Ctrl-R search.
- [ ] `NAME=value cmd` (for one command only) and unexported shell variables: not supported.
- [ ] `2>`, `2>&1`, `&&`, `||`, scripts (`sh FILE`), `set --`: not yet. (`sh -c` and positional parameters: done, DECISIONS 2026-12-05.)
