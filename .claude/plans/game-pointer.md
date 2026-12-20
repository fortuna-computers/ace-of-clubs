# Plan: the game library hides the pointer in full screen by default (18.17.1)

## Goal

A full-screen game shows no mouse pointer unless it asks for one. Windows stay as they are.
Decision: `modules/apps/game.md` "Pointer hidden by default in full screen (18.17.1)".

## Facts (checked)

- `sdk/game/game.h:102`: `game_pointer(bool show)`: full screen shown (default) or hidden;
  a window ignores it.
- `sdk/game/game_backend_card.c:25`: `static bool pointer_hidden;` (false = shown);
  `gb_card_pointer` (`:158-162`) sets it and sends 0xF2 when the card is held; the full-screen
  start applies it (`:268`); `c_close` shows the pointer again before giving the card back
  (`:217-221`).
- Users of the mouse in full screen: `programs/games/solitaire/solitaire.c` (drags cards: must
  now call `game_pointer(true)`); `programs/scrsavers/starfield/starfield.c` already hides it
  (the call stays harmless). Grep `programs/` again for other mouse users (`GAME_` mouse events,
  Lua `game.pointer`, `.lua`/`.tl` games under `programs/games/` and `programs/demos/`) before
  the commit.

## Steps

1. `pointer_hidden` starts true (rename to `pointer_shown = false` if it reads clearer). Make sure
   the value is applied on every way into full screen: `game_open(GAME_FULLSCREEN)`, the
   Ctrl+Enter toggle (`game_fullscreen(true)`), and after the WM hands the card back and forth
   (`wm_lend`, the card's mode switch keeps a hidden pointer hidden: protocol.md "Mouse pointer").
2. Solitaire (and any other full-screen mouse user found) calls `game_pointer(true)` after
   `game_open`.
3. `game.h` comment: hidden by default in full screen, shown on request; a window ignores it.
4. Lua: `programs/lualib/game.so/lgame_input.c` needs no code change; its doc does.
5. Tests: `test/board/game.t` / `gamelua.t` (they run full screen and can fail with ENODEV:
   see FAILURE.md) need no change unless they check the pointer. A host test of the backend's
   start sequence if one exists for `game_backend_card.c` (grep `sdk/game/test/`).
6. Docs: `doc/game/game-h.md` (`game_pointer`), `doc/game/lua.md` (`game.pointer`), the
   tutorial if it mentions the pointer (grep `doc/game/`).
7. Hand check (COVERAGE): Snake full screen shows no pointer; Solitaire full screen shows it;
   leaving full screen (Ctrl+Enter) shows the pointer on the desktop.
