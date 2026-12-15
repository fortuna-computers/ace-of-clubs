# Snake

![screenshot: Snake at the end of a game, "Game over" over the board](img/snake.png)

## What it does

The classic game. A snake crawls around a board of 20 by 14 cells and grows
by one cell every time it eats an apple. It dies if it hits the wall or its own
body. The score is the snake's length; the best one is kept in
`$HOME/.scores` (see [Games](README.md)). Filling the whole board wins.

## How to use it

Start it from the Start menu (**Games**, **Snake**) or run
`/sys/games/snake`. It needs the window manager; without it, it prints
`snake: can't reach the window manager: <reason>` and exits with status 1.
Any argument prints `usage: snake` and exits with status 2.

The snake starts with 3 cells, heading right. It moves on its own, one cell at
a time, and gets faster every 5 apples (from 8 steps per 60 frames to 3 at
most). The cell its tail has just left is free: the head may move into it.
Up to two turns are kept waiting between steps, so a quick right-then-down
works. Turning back on itself is ignored.

The line at the top shows the length, the best length and, at the right,
`Paused` or `Muted`. When the game ends it says `Game over` (or `You filled the
board!`), and `New best!` when the length beats the saved one.

## Keys

| Key | Does |
|---|---|
| Arrows | Steer |
| P | Pause or resume |
| M | Mute or unmute |
| F2 | New game |
| Esc | Quit |

Losing the focus pauses the game.
