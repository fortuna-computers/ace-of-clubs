# vi

A full vi/ex text editor: [neatvi](https://github.com/aligrudi/neatvi) by Ali
Gholami Rudi (ISC licence), with small changes for Ace of Clubs.

## Synopsis

```
vi [FILE...]
```

## Description

`vi` has the normal, insert and ex modes, counts, motions, `x`, `dd`, `yy`,
`p`, undo and redo (`u`, Ctrl-R), `.`, marks, registers, `/` and `?` search
(with its own regular expressions), `:s`, `:w`, `:q`, `:wq`, `:q!`, `:e`, several
buffers, UTF-8 text and syntax highlighting. It uses the size of the terminal.
Neatvi's own manual describes its commands and its `.neatvi` start file
(`$HOME/.neatvi`, or the `EXINIT` variable).

## Keys

Besides the vi keys:

| Key | Action |
|---|---|
| Ctrl-C | the same as Esc |
| arrow keys | `k j l h`: in insert mode they end insert, then move |
| PgUp, PgDn | a screen up or down (Ctrl-B, Ctrl-F) |

## Oddities

- `:!`, filters (`!`, `:r !cmd`, `:w !cmd`) and the language-server commands
  are not supported: they print "shell commands are not supported here".
- Ctrl-Z does nothing.
