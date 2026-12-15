// Host tests of the Lua binding of the game library (task 9.17g1): runs the
// Lua scripts named on the command line against the library's fake backend
// (sdk/game/test/fake_backend.h), which a script drives through the global
// table `fake`. The fake's clock moves on when the loop waits, so a game
// runs in no real time. `require 'game'` finds luaopen_game directly.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#include <fortuna_client.h>
#include "fake_audio.h"
#include "fake_backend.h"

int luaopen_game(lua_State *L);

// The card backend is linked but never selected here (full screen is tested in
// sdk/game/test): the library's own call to open the card just fails.
int ace_gpu_open(int flags)
{
    (void)flags;
    errno = ENODEV;
    return -1;
}

static int f_reset(lua_State *L)
{
    (void)L;
    fake_reset();
    fa_reset();
    return 0;
}

// Everything drawn so far, as a string; and what the encoders make of the same call.
static int f_drawn(lua_State *L)
{
    size_t n;
    const uint8_t *p = fake_drawn(&n);
    lua_pushlstring(L, (const char *)p, n);
    return 1;
}

static int f_batches(lua_State *L)
{
    lua_pushinteger(L, fake_batches());
    return 1;
}

static int f_opens(lua_State *L)
{
    lua_pushinteger(L, fake_opens());
    return 1;
}

static int f_closes(lua_State *L)
{
    lua_pushinteger(L, fake_closes());
    return 1;
}

static int f_slots(lua_State *L)
{
    lua_pushinteger(L, fake_slots_live());
    return 1;
}

static int f_fail_open(lua_State *L)
{
    fake_fail_open((int)luaL_checkinteger(L, 1));
    return 0;
}

static int f_clear(lua_State *L)
{
    uint8_t b[8];
    lua_pushlstring(L, (char *)b, (size_t)fc_clear(b, sizeof b, (uint8_t)luaL_checkinteger(L, 1)));
    return 1;
}

static int f_rect(lua_State *L)
{
    uint8_t b[16];
    int n = fc_rect(b, sizeof b, (int16_t)luaL_checkinteger(L, 1), (int16_t)luaL_checkinteger(L, 2),
                    (uint16_t)luaL_checkinteger(L, 3), (uint16_t)luaL_checkinteger(L, 4),
                    (uint8_t)luaL_checkinteger(L, 5), lua_toboolean(L, 6));
    lua_pushlstring(L, (char *)b, (size_t)n);
    return 1;
}

static int f_line(lua_State *L)
{
    uint8_t b[16];
    int n = fc_line(b, sizeof b, (int16_t)luaL_checkinteger(L, 1), (int16_t)luaL_checkinteger(L, 2),
                    (int16_t)luaL_checkinteger(L, 3), (int16_t)luaL_checkinteger(L, 4),
                    (uint8_t)luaL_checkinteger(L, 5));
    lua_pushlstring(L, (char *)b, (size_t)n);
    return 1;
}

static int f_text(lua_State *L)
{
    uint8_t b[128];
    size_t len;
    const char *s = luaL_checklstring(L, 6, &len);
    int n = fc_text(b, sizeof b, (int16_t)luaL_checkinteger(L, 1), (int16_t)luaL_checkinteger(L, 2),
                    (uint16_t)luaL_checkinteger(L, 3), (uint8_t)luaL_checkinteger(L, 4),
                    (uint8_t)luaL_checkinteger(L, 5), s, (uint16_t)len);
    lua_pushlstring(L, (char *)b, (size_t)n);
    return 1;
}

// image(x, y, slot): the plain image command.
static int f_image(lua_State *L)
{
    uint8_t b[16];
    int n = fc_image(b, sizeof b, (int16_t)luaL_checkinteger(L, 1), (int16_t)luaL_checkinteger(L, 2),
                     (uint16_t)luaL_checkinteger(L, 3));
    lua_pushlstring(L, (char *)b, (size_t)n);
    return 1;
}

// image_ex(x, y, slot, flip_h, flip_v, rotation 0-3, rx, ry, rw, rh)
static int f_image_ex(lua_State *L)
{
    uint8_t b[16];
    FcImageOptions o = {
        .flip_h = lua_toboolean(L, 4), .flip_v = lua_toboolean(L, 5),
        .rotation = (FcRotation)luaL_checkinteger(L, 6),
        .region = luaL_optinteger(L, 9, 0) > 0,
        .rx = (uint16_t)luaL_optinteger(L, 7, 0), .ry = (uint16_t)luaL_optinteger(L, 8, 0),
        .rw = (uint16_t)luaL_optinteger(L, 9, 0), .rh = (uint16_t)luaL_optinteger(L, 10, 0),
    };
    int n = fc_image_advanced(b, sizeof b, (int16_t)luaL_checkinteger(L, 1),
                              (int16_t)luaL_checkinteger(L, 2), (uint16_t)luaL_checkinteger(L, 3), &o);
    lua_pushlstring(L, (char *)b, (size_t)n);
    return 1;
}

static void push_card(wm_event ev)
{
    ev.type = WM_EV_CARD;
    ev.window = 1;
    fake_push(&ev);
}

// key(hid, pressed [, ch])
static int f_key(lua_State *L)
{
    wm_event ev = { 0 };
    ev.card.type = FC_EV_KEYBOARD;
    ev.card.key.hid = (uint8_t)luaL_checkinteger(L, 1);
    ev.card.pressed = lua_toboolean(L, 2);
    ev.card.key.ch = (uint32_t)luaL_optinteger(L, 3, 0);
    push_card(ev);
    return 0;
}

// button(x, y, button 0-2 or 3 wheel up / 4 wheel down, pressed)
static int f_button(lua_State *L)
{
    wm_event ev = { 0 };
    ev.card.type = FC_EV_MOUSE_BUTTON;
    ev.card.pressed = lua_toboolean(L, 4);
    int b = (int)luaL_checkinteger(L, 3);
    ev.card.mouse_button = (FcMouseButton){
        .button = b == 0 ? FC_BUTTON_LEFT : b == 1 ? FC_BUTTON_RIGHT : b == 2 ? FC_BUTTON_MIDDLE
                : b == 3 ? FC_BUTTON_WHEEL_UP : FC_BUTTON_WHEEL_DOWN,
        .x = (int16_t)luaL_checkinteger(L, 1), .y = (int16_t)luaL_checkinteger(L, 2),
    };
    push_card(ev);
    return 0;
}

static int f_motion(lua_State *L)
{
    wm_event ev = { 0 };
    ev.card.type = FC_EV_MOUSE_MOTION;
    ev.card.mouse_motion = (FcMouseMotion){ .x = (int16_t)luaL_checkinteger(L, 1),
                                            .y = (int16_t)luaL_checkinteger(L, 2) };
    push_card(ev);
    return 0;
}

static int f_focus(lua_State *L)
{
    wm_event ev = { .type = WM_EV_FOCUS, .window = 1, .focus_in = lua_toboolean(L, 1) };
    fake_push(&ev);
    return 0;
}

static int f_close_requested(lua_State *L)
{
    (void)L;
    wm_event ev = { .type = WM_EV_CLOSE_REQUESTED, .window = 1 };
    fake_push(&ev);
    return 0;
}

// The audio backend's calls so far: a list of {kind, hz, level, wave, handle}.
static int f_audio_calls(lua_State *L)
{
    static const char *const kinds[] = { "play", "set", "release", "beep" };
    lua_newtable(L);
    for (int i = 0; i < fa_count(); i++) {
        const fa_call *c = fa_get(i);
        lua_newtable(L);
        lua_pushstring(L, kinds[c->kind]);
        lua_setfield(L, -2, "kind");
        lua_pushinteger(L, c->hz);
        lua_setfield(L, -2, "hz");
        lua_pushinteger(L, c->level);
        lua_setfield(L, -2, "level");
        lua_pushinteger(L, c->wave);
        lua_setfield(L, -2, "wave");
        lua_pushinteger(L, c->handle);
        lua_setfield(L, -2, "handle");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

static const luaL_Reg fake_functions[] = {
    { "audio_calls", f_audio_calls },
    { "reset", f_reset }, { "drawn", f_drawn }, { "batches", f_batches },
    { "opens", f_opens }, { "closes", f_closes }, { "slots", f_slots },
    { "fail_open", f_fail_open },
    { "clear_bytes", f_clear }, { "rect_bytes", f_rect }, { "line_bytes", f_line },
    { "text_bytes", f_text }, { "image_bytes", f_image }, { "image_ex_bytes", f_image_ex },
    { "key", f_key }, { "button", f_button }, { "motion", f_motion }, { "focus", f_focus },
    { "close_requested", f_close_requested },
    { NULL, NULL },
};

static int traceback(lua_State *L)
{
    luaL_traceback(L, L, lua_tostring(L, 1), 1);
    return 1;
}

int main(int argc, char **argv)
{
    int failed = 0;
    for (int i = 1; i < argc; i++) {
        lua_State *L = luaL_newstate();
        luaL_openlibs(L);
        luaL_requiref(L, "game", luaopen_game, 1);
        lua_pop(L, 1);
        luaL_newlib(L, fake_functions);
        lua_setglobal(L, "fake");
        fake_reset();
        lua_pushcfunction(L, traceback);
        if (luaL_loadfile(L, argv[i]) != LUA_OK || lua_pcall(L, 0, 0, 1) != LUA_OK) {
            fprintf(stderr, "%s: %s\n", argv[i], lua_tostring(L, -1));
            failed++;
        } else {
            printf("test_lgame: %s passed\n", argv[i]);
        }
        lua_close(L);
    }
    return failed != 0;
}
