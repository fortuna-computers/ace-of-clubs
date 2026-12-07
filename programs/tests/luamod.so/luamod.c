// luamod: the test Lua C module (task 5.1), loaded by /bin/tests/dltest.lua.
// Each function checks one way a module reaches the outside: Lua's API (in
// the lua program), the kernel's functions, the program's environ, and its
// own global state (one copy per process).
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "lauxlib.h"
#include "lua.h"

extern char **environ;

static int calls;   // this module's own state

// add(a, b): Lua's API only.
static int add(lua_State *L)
{
    lua_pushnumber(L, luaL_checknumber(L, 1) + luaL_checknumber(L, 2));
    return 1;
}

// pid(): a kernel function.
static int pid(lua_State *L)
{
    lua_pushinteger(L, getpid());
    return 1;
}

// env(name): getenv (the kernel's) and a walk of environ (the program's
// variable, which the loader hands the module too); both values, which must
// agree.
static int env(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    size_t length = lua_rawlen(L, 1);
    const char *walked = NULL;
    for (char **e = environ; e != NULL && *e != NULL; e++)
        if (strncmp(*e, name, length) == 0 && (*e)[length] == '=')
            walked = *e + length + 1;
    lua_pushstring(L, getenv(name));
    lua_pushstring(L, walked);
    return 2;
}

// count(): how many times it was called in this process.
static int count(lua_State *L)
{
    lua_pushinteger(L, ++calls);
    return 1;
}

int luaopen_luamod(lua_State *L)
{
    static const luaL_Reg functions[] = {
        { "add", add },
        { "pid", pid },
        { "env", env },
        { "count", count },
        { NULL, NULL },
    };
    luaL_newlib(L, functions);
    return 1;
}
