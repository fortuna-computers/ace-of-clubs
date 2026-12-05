# The shell (sh)

`sh` is the computer's command shell: you type a command line, it runs the
programs on it. It lives on the ROM disk. For now you start it from kshell:

    /> /rom/sh
    /$ hello world
    Hello, world!
    argv[0] = "hello"
    argv[1] = "world"
    /$ exit
    />

`exit` (or Ctrl-D on an empty line) goes back to kshell.

## Running programs

Type a program's name and its arguments. The shell looks for the program
in the current directory first, then in each directory of the `PATH`
variable (`/rom` by default), so the ROM disk's programs run from anywhere.
A name with a `/` in it is a path: `/sd/games/snake`, `./mytool`.

| You type | What happens |
|----------|--------------|
| `prog a b` | runs `prog` with two arguments |
| `prog "a b" 'c d'` | quotes keep spaces: two arguments |
| `a \| b` | `a`'s output is `b`'s input (up to 8 commands) |
| `prog < in.txt` | input from a file |
| `prog > out.txt` | output to a file (replaced) |
| `prog >> log.txt` | output added to the end of a file |
| `prog &` | runs in the background; the shell prompts again at once |
| `a; b` | runs `a`, then `b` |
| `# text` | a comment |

**Ctrl-C** stops the program (the whole pipeline) running in the
foreground. Background programs and the shell itself are not affected; at
the prompt Ctrl-C does nothing.

**Background jobs.** `count 30 &` prints the job's number, `[5]`. When it
ends, the shell says so before the next prompt (`[5] done  count 30`).
`jobs` lists the ones still running.

**Exit codes.** `$?` is the last command's exit code: 0 for success, 130
after Ctrl-C, 141 when it wrote to a pipe nobody reads, 127 when the
command was not found, 126 when it is not a program.

## Variables

Every variable is an environment variable: programs the shell starts get a
copy of them all.

    /$ NAME=Ace
    /$ hello $NAME "${NAME}s" '$NAME'
    ...
    argv[1] = "Ace"
    argv[2] = "Aces"
    argv[3] = "$NAME"
    /$ set
    PATH=/rom
    PS1=\w$ 
    NAME=Ace
    /$ unset NAME

Inside double quotes `$NAME` is replaced, and `\"`, `\\`, `\$` stand for
the character itself; single quotes keep everything as typed. A variable
that isn't set is replaced by nothing.

`PS1` is the prompt: `\w` shows the current directory, `\$` a `$`, `\\` a
backslash. The default is `\w$ `.

## Built-in commands

| Command | |
|---------|--|
| `cd [DIR]` | change directory (no DIR: `$HOME`, or `/`) |
| `pwd` | show the current directory |
| `set` | list the variables |
| `unset NAME...` | remove variables |
| `jobs` | list the background jobs |
| `exit [CODE]` | leave the shell |

Built-ins can't be piped, redirected or run with `&`.

## Not yet

Command history and arrow keys (the line is edited with Backspace and
Ctrl-U only), `2>`, `&&`, `||`, `NAME=value command`, and shell scripts.
