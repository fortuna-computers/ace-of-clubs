# Game development

Writing games for Ace of Clubs in C with the game library, `sdk/game/`
(`<game.h>`). A game gets a 320x240 area in a window, draws with calls that
the graphics card runs itself, keeps its images on the card, reads the
keyboard and the mouse, and runs a loop at up to 60 frames a second.

The library is static: a game links it with `$(ACE_GAME_ONLY)` (make) or
`${ACE_GAME_ONLY}` (CMake) and uses the window manager's client as a
[shared library](../developer/shared-libraries.md) (`ACE_USES = wm`, CMake
`USES wm`); `$(ACE_GAME)` compiles the client in too (see
[Getting started with the SDK](../developer/getting-started-sdk.md)). The
window manager must be running.

- [Overview](overview.md)
- [Tutorial: Catch](tutorial.md)
- [game.h](game-h.md)
- [Sound](audio.md): beep and synth effects
- [Games in Lua](lua.md): `require "game"`, and the `game` runner; games can also be written in [Teal](../developer/lua/teal.md)
