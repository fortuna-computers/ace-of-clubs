// game.keyboard and game.mouse (task 9.17g1). Key names are LÖVE's, from one
// HID -> name table; the mouse is tracked from the events the loop delivers.
#include <math.h>
#include <string.h>

#include "lgame.h"

#define K(hid, name) [hid] = name

static const char *const key_names[256] = {
    K(0x04, "a"), K(0x05, "b"), K(0x06, "c"), K(0x07, "d"), K(0x08, "e"), K(0x09, "f"),
    K(0x0A, "g"), K(0x0B, "h"), K(0x0C, "i"), K(0x0D, "j"), K(0x0E, "k"), K(0x0F, "l"),
    K(0x10, "m"), K(0x11, "n"), K(0x12, "o"), K(0x13, "p"), K(0x14, "q"), K(0x15, "r"),
    K(0x16, "s"), K(0x17, "t"), K(0x18, "u"), K(0x19, "v"), K(0x1A, "w"), K(0x1B, "x"),
    K(0x1C, "y"), K(0x1D, "z"),
    K(0x1E, "1"), K(0x1F, "2"), K(0x20, "3"), K(0x21, "4"), K(0x22, "5"), K(0x23, "6"),
    K(0x24, "7"), K(0x25, "8"), K(0x26, "9"), K(0x27, "0"),
    K(0x28, "return"), K(0x29, "escape"), K(0x2A, "backspace"), K(0x2B, "tab"),
    K(0x2C, "space"), K(0x2D, "-"), K(0x2E, "="), K(0x2F, "["), K(0x30, "]"),
    K(0x31, "\\"), K(0x33, ";"), K(0x34, "'"), K(0x35, "`"), K(0x36, ","), K(0x37, "."),
    K(0x38, "/"), K(0x39, "capslock"),
    K(0x3A, "f1"), K(0x3B, "f2"), K(0x3C, "f3"), K(0x3D, "f4"), K(0x3E, "f5"), K(0x3F, "f6"),
    K(0x40, "f7"), K(0x41, "f8"), K(0x42, "f9"), K(0x43, "f10"), K(0x44, "f11"), K(0x45, "f12"),
    K(0x49, "insert"), K(0x4A, "home"), K(0x4B, "pageup"), K(0x4C, "delete"),
    K(0x4D, "end"), K(0x4E, "pagedown"),
    K(0x4F, "right"), K(0x50, "left"), K(0x51, "down"), K(0x52, "up"),
    K(0xE0, "lctrl"), K(0xE1, "lshift"), K(0xE2, "lalt"), K(0xE3, "lgui"),
    K(0xE4, "rctrl"), K(0xE5, "rshift"), K(0xE6, "ralt"), K(0xE7, "rgui"),
};

const char *lgame_key_name(uint8_t hid)
{
    return key_names[hid] ? key_names[hid] : "unknown";
}

int lgame_key_code(const char *name)
{
    for (int i = 0; i < 256; i++) {
        if (key_names[i] && strcmp(key_names[i], name) == 0)
            return i;
    }
    return -1;
}

// ---- game.keyboard ----

// isDown(name, ...): true if any of the keys is held.
static int kb_is_down(lua_State *L)
{
    int n = lua_gettop(L);
    luaL_checkstring(L, 1);
    bool any = false;
    for (int i = 1; i <= n; i++) {
        const char *name = luaL_checkstring(L, i);
        int code = lgame_key_code(name);
        if (code < 0)
            return luaL_argerror(L, i, lua_pushfstring(L, "unknown key '%s'", name));
        if (game_key_down((uint8_t)code))
            any = true;
    }
    lua_pushboolean(L, any);
    return 1;
}

int lgame_open_keyboard(lua_State *L)
{
    static const luaL_Reg fns[] = { { "isDown", kb_is_down }, { NULL, NULL } };
    luaL_newlib(L, fns);
    return 1;
}

// ---- game.mouse ----

static int mouse_x, mouse_y;
static unsigned mouse_buttons;      // bit n: button n (0 left, 1 right, 2 middle)

void lgame_input_reset(void)
{
    mouse_x = mouse_y = 0;
    mouse_buttons = 0;
}

void lgame_input_event(const game_event *ev)
{
    switch (ev->type) {
    case GAME_EV_MOUSE_DOWN:
    case GAME_EV_MOUSE_UP:
        if (ev->button >= 0 && ev->button < 3) {
            if (ev->type == GAME_EV_MOUSE_DOWN)
                mouse_buttons |= 1u << ev->button;
            else
                mouse_buttons &= ~(1u << ev->button);
        }
        mouse_x = ev->x;
        mouse_y = ev->y;
        break;
    case GAME_EV_MOUSE_MOVE:
        mouse_x = ev->x;
        mouse_y = ev->y;
        break;
    default:
        break;
    }
}

static int mouse_get_position(lua_State *L)
{
    lua_pushinteger(L, mouse_x);
    lua_pushinteger(L, mouse_y);
    return 2;
}

static int mouse_is_down(lua_State *L)
{
    lua_Integer b = luaL_checkinteger(L, 1);
    luaL_argcheck(L, b >= 1 && b <= 3, 1, "button must be 1 (left), 2 (right) or 3 (middle)");
    lua_pushboolean(L, mouse_buttons >> (b - 1) & 1);
    return 1;
}

// setVisible(show): game_pointer (full screen; a window ignores it).
static int mouse_set_visible(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TBOOLEAN);
    game_pointer(lua_toboolean(L, 1));
    return 0;
}

int lgame_open_mouse(lua_State *L)
{
    static const luaL_Reg fns[] = {
        { "setVisible", mouse_set_visible },
        { "getPosition", mouse_get_position },
        { "isDown", mouse_is_down },
        { NULL, NULL },
    };
    luaL_newlib(L, fns);
    return 1;
}
