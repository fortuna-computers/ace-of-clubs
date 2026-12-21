# Drop

## What it does

A falling-blocks puzzle. Pieces of four squares fall into a well 10 cells wide
and 20 tall. Fill a whole row and it disappears, and everything above it moves
down. The game ends when a new piece has no room to appear. There are seven
shapes (a line, a square, T, S, Z, J and L), each with its own color. They
come from a shuffled bag, so every seven pieces hold each shape once. The
next piece is shown at the right. There is no ghost piece and no hold.

## How to use it

Start it from the Start menu (**Games**, **Drop**) or run `/sys/games/drop`.
It needs the window manager; without it, it prints
`drop: can't reach the window manager: <reason>` and exits with status 1. Any
argument prints `usage: drop` and exits with status 2.

The right side shows the next piece, the score, the lines cleared, the level
and the best score (kept in `$HOME/.scores`, see [Games](README.md)); `Paused`
or `Muted` appears under them. The keys are listed at the left.

### Scoring

- Soft drop: 1 point per row. Hard drop: 2 points per row.
- Rows cleared at once, times the level: 1 row 100, 2 rows 300, 3 rows 500, 4 rows 800.
- The level goes up every 10 lines, and the piece falls faster: one row every
  48 steps of 1/60 s at level 1, 4 fewer at each level, down to 4.

A rotation that would overlap a wall or a block is moved one cell left, then one
right; if neither fits, it does nothing.

### Sound

Short ticks for moving and rotating, a thud when a piece lands, a rising
arpeggio for 1 to 3 rows, a chord for 4, a jingle at each new level and a
falling slide at the end. During the game, the Russian folk song
"Korobeiniki" (1861) loops in a simple three-voice arrangement, and gets faster
with the level (140 beats per minute at level 1, 10 more per level, up to 220).

## Keys

| Key | Does |
|---|---|
| Left, Right | Move (held: repeats after a short pause) |
| Up | Rotate clockwise |
| Down | Soft drop (held: keeps dropping) |
| Space | Hard drop |
| P | Pause or resume |
| M | Mute or unmute |
| F2 | New game |
| Esc | Quit |

Losing the focus pauses the game.
