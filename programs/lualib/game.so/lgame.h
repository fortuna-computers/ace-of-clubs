// Lua binding of the game library (task 9.17g1), internal header. The module's
// files, one job each:
//   lgame.c           luaopen_game, game.run and the callbacks, timer, window, event
//   lgame_graphics.c  game.graphics: drawing state, shapes, text, images, quads
//   lgame_audio.c     game.audio: Sources over the Sound calls
//   lgame_input.c     game.keyboard (the HID -> name table), game.mouse
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "game.h"
#include "lauxlib.h"
#include "lua.h"

// game.run's state, for the other files.
bool lgame_running(void);        // between game_open and game_close
int lgame_generation(void);      // bumped at each game_close: older images are gone

// game.graphics
void lgame_graphics_reset(void); // colors back to their defaults (a run starts)
int lgame_open_graphics(lua_State *L);   // pushes the table

// game.keyboard and game.mouse
void lgame_input_reset(void);
void lgame_input_event(const game_event *ev);   // tracks the mouse
const char *lgame_key_name(uint8_t hid);        // "unknown" for an unmapped code
int lgame_key_code(const char *name);           // the HID code, or -1
int lgame_open_keyboard(lua_State *L);
int lgame_open_mouse(lua_State *L);

// game.audio
int lgame_open_audio(lua_State *L);
