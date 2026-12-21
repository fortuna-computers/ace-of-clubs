# Game development

Writing games for Ace of Clubs in C with the game library, `sdk/game/`
(`<game.h>`). A game gets a 320x240 area in a window, draws with calls that
the graphics card runs itself, keeps its images on the card, reads the
keyboard and the mouse, and runs a loop at up to 60 frames a second.

A game uses the library as a [shared library](../developer/shared-libraries.md)
(`libgame.so.1`, which needs `libaudio.so.1` and `libwm.so.1`): `ACE_USES = game`
(make) or `USES game` (CMake). To link a private copy instead, add
`$(ACE_GAME_ONLY)` (with `ACE_USES = wm`) or `$(ACE_GAME)` (all static) to its
sources (see [Getting started with the SDK](../developer/getting-started-sdk.md)).
The window manager must be running.

- [Overview](game-overview.md)
- [Tutorial: Catch](game-tutorial.md)
- [game.h](game-h.md)
- [Sound](audio.md): beep and synth effects
- [Games in Lua](game-lua.md): `require "game"`, and the `game` runner; games can also be written in [Teal](../developer/lua/teal.md)
