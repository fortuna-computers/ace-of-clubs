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
key, mouse button, mouse move or wheel turn. It hides the mouse pointer while it
runs and makes no sound.

## When it starts

The window manager starts the saver once the keyboard and mouse have been idle
for `wm.screensaver_minutes` minutes (default 10; 0 turns it off). `wm.screensaver`
names the program (a file name, no folder; unset means `starfield`, `none` turns it off). The
[Settings](settings.md) app's Screen saver page edits both keys and previews a saver. Both
keys are read at start and by `wm reload`, which restarts the idle count. The
saver does not start while another program has the card full screen. A saver
that cannot start (a missing file, say) is logged (`screensaver: couldn't start`)
with no dialog, and not tried again until the next key or mouse event. The input
that ends the saver is taken by it: it does not reach the window that has the
focus.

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
