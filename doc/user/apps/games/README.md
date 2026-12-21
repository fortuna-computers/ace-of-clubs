# Games

Small games for the window manager, written on the [game library](../../../game/game-overview.md).
Each one opens a 320x240 window. Start them from the Start menu's **Games**
submenu, or from the shell (they are in `/sys/games`, not on the `PATH`).

- [Snake](snake.md)
- [Drop](drop.md)
- [Lander](lander.md)
- [Swarm](swarm.md)
- [Solitaire](solitaire.md)

## Keys every game has

| Key | Does |
|---|---|
| Esc | Quit (the window's close box does the same) |
| P | Pause or resume |
| M | Mute or unmute the sound (not remembered) |
| F2 | New game |

[Solitaire](solitaire.md) is played with the mouse and has no pause. A game that runs in real time also pauses when its window loses the focus.
Ctrl+Enter switches a game to full screen and back.

## High scores

The best score of each game is kept in `$HOME/.scores` (`/sd/home/.scores`
when `$HOME` is not set), one line per game: `snake 24` (Solitaire keeps its fastest win in seconds). If the file can't be
read or written, the game logs it to the window manager's log and plays on.
Delete a line to reset that game's score.

## Sound

Every game has sound effects and its own tune, made by the synthesizer (the
master volume is set with [volume](../shell/volume.md)). The M key mutes it;
pausing silences it too.
