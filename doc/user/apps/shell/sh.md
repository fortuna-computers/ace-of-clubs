# sh

The shell. `init` starts it at boot on the serial terminal.

## Synopsis

```
sh
sh -c COMMAND [NAME [ARG...]]
```

## Description

`sh` reads a line, runs it, and shows the prompt again. It is a small Unix-style
shell, written for Ace of Clubs, with a line editor.

**Commands.** A command is a program name and arguments. A name with a `/` is a
path. Otherwise `sh` looks in the current directory first, then in each
directory of `PATH` (default `/sys/sh:/sys/wm:/sd/bin`), and runs the first file that has the execute
bit; a file without it is skipped, so a name with no executable match is `command not found`.
A path to a file without the execute bit prints `permission denied (chmod +x NAME?)`. Exit
codes: 127 not found, 126 found but not runnable, 2 a syntax error. A script (a file with the execute bit whose first line is `#!/sys/sh/lua`, for example) runs through the interpreter that line names (`chmod +x` first; see [posix_spawn](../../../developer/posix/spawn.md)).

| Syntax | Meaning |
|---|---|
| `a "b c" 'd e' f\ g` | quotes and `\` keep spaces; `"..."` expands `$`, `'...'` does not |
| `a \| b` | pipe (up to 8 commands) |
| `< file`, `> file`, `>> file` | redirect input, output, append |
| `2> file`, `2>> file`, `N< file` | the same for another fd: a digit 0-2 right before the operator, no space |
| `N>&M`, `N<&M`, `>&2` | make fd N a copy of fd M (0-2); `>&2` is `1>&2` |
| `a; b` | one after the other |
| `a &` | run in the background |
| `NAME=value` | set a variable (all variables are environment variables) |
| `$NAME`, `${NAME}`, `$?` | a variable, the last exit code |
| `$0`-`$9`, `${10}`, `$#`, `$@`, `$*` | parameters (with `sh -c`) |
| `# text` | comment |

Redirections apply left to right, after the pipe is set up, and a command has at most 8:

```
weather 2>/sd/w.log &       # keep a program's error output in a file
prog >out 2>&1              # both streams to one file
prog 2>&1 | less            # both streams through a pipe
echo oops >&2               # a script's error message
```

Order matters: `prog >f 2>&1` sends both to `f`, but `prog 2>&1 >f` sends only stdout to `f`
(stderr goes where stdout was, the terminal or the pipe). `prog >f 2>f` opens `f` twice, so the
two streams overwrite each other: use `2>&1`. Only fds 0, 1 and 2 exist for a program, so
`3>f`, `>&3`, `>&-`, `>&file` and `&>` are syntax errors. A digit is an fd only when it is one
unquoted character touching the operator: `echo 2 >f` and `echo a2>f` write `2` and `a2`.

A line has at most 8 pipelines of at most 8 commands, 32 words per command and
510 bytes.

**Built-in commands:** `cd [DIR]`, `pwd`, `exit [CODE]`, `shift`, `set`,
`unset NAME...`, `jobs`, `kshell`, `alias`, `unalias`. They cannot be piped,
redirected or backgrounded.

**Aliases.** `alias NAME=TEXT` replaces the first word of a command with TEXT
(which can hold options, pipes and `;`). `alias` alone lists them, `alias NAME`
shows one, `unalias NAME...` and `unalias -a` remove them. Up to 32.

**Prompt.** The variable `PS1` is the prompt: `\w` is the current directory, `\$`
a `$`, `\\` a backslash. Default `\w$ `.

**Keys.** Left and Right, Home and End (or Ctrl-A and Ctrl-E) move; Up and
Down browse the history; Backspace and Delete erase; Ctrl-K erases to the end
of the line and Ctrl-U the whole line; Tab completes names (the first word of a command: built-ins, folders' executable files only); Ctrl-L clears the
screen. A line wider than the terminal wraps onto more rows and stays fully
editable (the keys above cross the rows; sh reads the terminal's width at each
prompt). Wide characters (CJK, emoji) and escape sequences in `PS1` throw the
cursor off, and resizing the window in the middle of a line garbles it until the
next prompt. **Ctrl-C** stops the running program (and its whole pipeline); at the
prompt it does nothing. **Ctrl-D** at an empty line ends the shell: `init`
starts a new one.

**Start file.** `$HOME/.shrc` runs before the first prompt. See
[Configuration](../../configuration.md).

## Options

`-c COMMAND [NAME [ARG...]]` runs COMMAND line by line, without a prompt,
`.shrc` or job control, with NAME as `$0` and the ARGs as `$1`...; it exits with
the last status. This is what `system()` runs.

## Examples

```sh
NAME="Ace of Clubs"; echo $NAME | tr a-z A-Z > /sd/out.txt
count 30 &
jobs
alias ll='ls -l'
```

## Oddities

- No `&&`, `||`, `if`, `while`, `for`, functions or globbing (`*`).
- An unquoted variable that expands to nothing is dropped (`echo $UNSET` passes
  no argument), but values are never split: `$X` holding spaces is one
  argument.
- `NAME=value` must be alone on the line (`X=1 cmd` is an error).
- Up to 8 background jobs are tracked; a 9th runs but is not announced.
- A killed program prints `Killed` (exit 137); a crash prints `Segmentation
  fault` (139).
