// hellomod: a sample Lua C module, built with the SDK (see ../README.md).
// Copy build/hellomod.so to /sd/lib/lua/ on the card, then in lua:
//   > hellomod = require "hellomod"
//   > hellomod.greet("you")       --> Hello, you, from pid 12
//   > hellomod.add(2, 3)          --> 5
#include <stdio.h>
#include <unistd.h>

#include "lauxlib.h"
#include "lua.h"

// greet(name): a string made with the C library, through the kernel.
static int greet(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    char text[96];
    snprintf(text, sizeof text, "Hello, %s, from pid %d", name, (int)getpid());
    lua_pushstring(L, text);
    return 1;
}

// add(a, b): Lua's own API only.
static int add(lua_State *L)
{
    lua_pushnumber(L, luaL_checknumber(L, 1) + luaL_checknumber(L, 2));
    return 1;
}

int luaopen_hellomod(lua_State *L)
{
    static const luaL_Reg functions[] = {
        { "greet", greet },
        { "add", add },
        { NULL, NULL },
    };
    luaL_newlib(L, functions);
    return 1;
}
