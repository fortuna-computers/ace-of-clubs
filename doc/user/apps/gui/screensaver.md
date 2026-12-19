# Screen savers

A screen saver is a program that fills the whole screen after the computer has
been idle for a while, and ends on the first key or mouse input. The only one
built in is `starfield`: stars flying towards you in white and two shades of
blue (the card has no gray).

You can run it by hand, from the shell:

    starfield

It takes no arguments (`starfield x` prints `usage: starfield` and exits 2). It
takes the card full screen (through the window manager when one runs, or
directly when not), ignores input for its first half second, then ends on any
key, mouse button, mouse move or wheel turn. It makes no sound.

## Where savers live

A saver is an ordinary program in `/sys/scrsavers/<name>`, or in
`/sd/scrsavers/<name>` (the SD card's copy wins when both exist).

## Writing one

A saver is a full-screen [`game.h`](../../../game/game-h.md) program: open with
`game_open("Name", GAME_FULLSCREEN)`, draw in the `draw` callback, and call
`game_quit()` on the first input event (`GAME_EV_KEY_DOWN`, `MOUSE_DOWN`,
`MOUSE_MOVE`, `WHEEL`) once about 500 ms have passed since `game_open`, so the
input that started it does not end it. Also end on `GAME_EV_QUIT`. The window
manager passes no arguments. The starfield's source is
`programs/scrsavers/starfield/`.
