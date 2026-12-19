# dfrotz

Plays text adventures (Z-machine story files) in the terminal: Frotz's "dumb" front end. In a
window, use [Frotz](../gui/frotz.md).

## Synopsis

```
dfrotz [options] STORY [BLORB]
```

## Description

`dfrotz` loads a Z-code story (`.z1`-`.z8`, or a `.zblorb` file) and plays it on standard
input and output, with no cursor addressing: it works in the UART terminal, in the
[terminal window](../gui/term.md) and over [ssh](ssh.md). You type commands, the story
answers. The status line (room, score or time) is printed above each reply. A story that
asks for a picture or a sound gets none.

The stories that ship with the system are in `/sys/zcode/` (each story's source and terms are in the
source tree's `programs/zcode/SOURCES.md`).
Start one with `dfrotz /sys/zcode/905.z5`.

Typing `save` or `restore` in the story asks for a file name (the default is
`STORY.qzl` in the current folder); saves are in the Quetzal format. `\help` in the game
lists the interpreter's own escapes (the screen contents, the clock for timed input, how
reverse video and output compression look).

## Options

| Option | Meaning |
|---|---|
| `-a`, `-A`, `-o`, `-O` | trace attribute setting or testing and object moves or lookups (for debugging a story) |
| `-f TYPE` | format codes for styles: `ansi`, `irc`, `bbcode` or `none` |
| `-h N`, `-w N` | screen height and width (default 24 and 80) |
| `-i` | ignore fatal errors |
| `-I N` | interpreter number the story sees |
| `-L FILE` | load this save file at the start |
| `-m` | no `***MORE***` prompts (needed when the input is a pipe) |
| `-p` | plain ASCII output |
| `-q` | quiet: no start-up messages |
| `-r OPTION` | runtime option, as the `\` escapes |
| `-R PATH` | restrict reading and writing to this folder |
| `-s N` | random number seed |
| `-S N` | transcript width |
| `-t` | set the Tandy bit |
| `-u N` | slots for multiple undo |
| `-v` | print the version |
| `-x` | expand the abbreviations `g`, `x`, `z` |
| `-Z N` | error checking: 0 none, 1 first only (default), 2 all, 3 exit after any |

Without a story, or with a wrong option, `dfrotz` prints its usage and exits with 1. A
story that cannot be read ends with `Fatal error: Cannot open story file` and status 1.

## Examples

```
$ dfrotz /sys/zcode/905.z5
$ printf 'inventory\nquit\ny\n' | dfrotz -m -p -q /sys/zcode/905.z5
```

## Notes

- It is Frotz 2.55 (David Griffith's tree of Stefan Jokisch's interpreter) with its
  `src/dumb` front end, unchanged; the licence is the GNU GPL, version 2 or later. The
  sources are in `programs/lib/frotz/` and `programs/sh/dfrotz/`.
- Stack use is about 4 KB (the default 8 KB is enough). The story is read into memory
  (Lost Pig, the largest shipped, is 285 KB).
