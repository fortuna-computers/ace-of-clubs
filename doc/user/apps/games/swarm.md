# Swarm

## What it does

An alien shooter. A formation of 32 aliens (4 rows of 8) sweeps sideways across
the window and steps down each time it reaches an edge. Your ship is at the
bottom: move it and shoot up. Every 3 seconds one alien breaks off and dives
toward you along a wavy path, firing once on the way; if it gets past the
bottom, it comes back from the top into its place. Aliens also fire downward on
their own (at most 3 enemy shots at once). There are no bunkers.

You have one shot on screen at a time. A hit by a shot or a diver costs a life,
clears the shots and makes the ship blink for one second, during which it
can't be hit. The game ends when you have no lives left, or when the formation
comes down to your ship's level.

When the formation is empty, the next wave starts, a little lower each time
(at most 30 pixels lower). The formation moves faster every 8 aliens you shoot
in a wave.

## How to use it

Start it from the Start menu (**Games**, **Swarm**) or run `/sys/games/swarm`.
It needs the window manager; without it, it prints
`swarm: can't reach the window manager: <reason>` and exits with status 1. Any
argument prints `usage: swarm` and exits with status 2.

The top line shows the score, the best score (kept in `$HOME/.scores`, see
[Games](README.md)), the lives and the wave.

### Scoring

- Top row alien 30, middle rows 20, bottom row 10.
- A diving alien is worth double.
- One extra life at 5000 points. You start with 3 lives.

### Sound

A fast downward chirp for your shot, a noise burst for a hit alien, a rising
whine while an alien dives, a long crash when you are hit and a short jingle for
an extra life or a new wave. The formation beats with four low notes, one per
few steps, and the beat speeds up as aliens die. There is no tune.

## Keys

| Key | Does |
|---|---|
| Left, Right | Move the ship |
| Space | Fire (hold it to fire again as soon as the shot is gone) |
| P | Pause or resume |
| M | Mute or unmute |
| F2 | New game |
| Esc | Quit |

Losing the focus pauses the game.
