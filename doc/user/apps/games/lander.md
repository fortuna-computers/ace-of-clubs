# Lander

## What it does

Land a small ship on a flat pad. The ground is rough and different every
round; gravity pulls the ship down, and the engine pushes it the way its nose
points, burning fuel. There are two pads: a wide one worth ×2 and a narrower
one worth ×5. A ship leaving through the left or right edge comes back on the
other side; above the top is allowed.

## How to use it

Start it from the Start menu (**Games**, **Lander**) or run `/sys/games/lander`.
It needs the window manager; without it, it prints
`lander: can't reach the window manager: <reason>` and exits with status 1. Any
argument prints `usage: lander` and exits with status 2.

The top line shows the score, the fuel left, the ships left and the best score
(kept in `$HOME/.scores`, see [Games](README.md)). The second line shows the
sideways speed (`vx`), the vertical speed (`vy`) and the angle. Each one is
green when it is inside the landing limit and red when it is not.

### Landing

A landing needs both feet on the same pad, the ship upright or one step
from it (angle -15, 0 or 15), `|vy|` under 1.0 and `|vx|` under 0.5 (pixels
per step of 1/60 s). Anything else is a crash: too fast, too tilted, off a
pad, or half on one.

- A landing scores (50 + fuel left / 10) × the pad's multiplier, and costs no ship.
- A crash costs a ship. You start with 3; at 0 the game is over.
- Press Space for the next round, with new ground and a full tank (1000).

The ship thrusts 0.05 pixels/step² while Up is held, against gravity of 0.015,
and turns in steps of 15°, up to 90° either way. With no fuel there is no thrust.

### Sound

A rough rumble while the engine runs, rising with the throttle; a jingle on a
landing, longer on the ×5 pad; a falling noise on a crash; one beep when the
fuel falls under 20 %. There is no background tune.

## Keys

| Key | Does |
|---|---|
| Up | Thrust (held) |
| Left, Right | Turn 15° (one step per press) |
| Space | Next round, after a landing or a crash |
| P | Pause or resume |
| M | Mute or unmute |
| F2 | New game |
| Esc | Quit |

Losing the focus pauses the game.
