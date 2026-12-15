// Lua binding of the game library (task 9.17g1): `require "game"`. The module
// table is also where the script's callbacks live (game.update, game.draw...);
// game.run() opens the game, runs the loop and calls them. An error in a
// callback ends the loop, closes the game and is raised again from game.run
// with a traceback.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "lgame.h"

#define MODULE_KEY "ace.game.module"    // registry: the module table
#define ERROR_KEY "ace.game.error"      // registry: the message of a failed callback

static struct {
    lua_State *L;
    bool running;       // game_open done, game_close not yet
    bool failed;        // a callback raised an error
    int generation;
    int fps;
} g = { .fps = 60 };

bool lgame_running(void)
{
    return g.running;
}

int lgame_generation(void)
{
    return g.generation;
}

// ---- Calling the script's callbacks ----

// The message handler: message plus traceback, as lua.c does.
static int traceback(lua_State *L)
{
    const char *msg = lua_tostring(L, 1);
    if (msg == NULL) {
        if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING)
            return 1;
        msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    }
    luaL_traceback(L, L, msg, 1);
    return 1;
}

// Push game[name] if it is a function; else push nothing.
static bool get_callback(lua_State *L, const char *name)
{
    lua_getfield(L, LUA_REGISTRYINDEX, MODULE_KEY);
    lua_getfield(L, -1, name);
    lua_remove(L, -2);
    if (lua_isfunction(L, -1))
        return true;
    lua_pop(L, 1);
    return false;
}

// Call the function pushed by get_callback with the nargs arguments above it,
// expecting nres results. On an error: remember the message, stop the loop,
// push nothing and return false.
static bool call(lua_State *L, int nargs, int nres)
{
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_insert(L, base);
    int status = lua_pcall(L, nargs, nres, base);
    lua_remove(L, base);
    if (status != LUA_OK) {
        lua_setfield(L, LUA_REGISTRYINDEX, ERROR_KEY);
        g.failed = true;
        game_quit();
        return false;
    }
    return true;
}

static void cb_update(void *user)
{
    (void)user;
    lua_State *L = g.L;
    if (g.failed || !get_callback(L, "update"))
        return;
    lua_pushnumber(L, 1.0 / g.fps);
    call(L, 1, 0);
}

static void cb_draw(void *user)
{
    (void)user;
    lua_State *L = g.L;
    if (g.failed || !get_callback(L, "draw"))
        return;
    call(L, 0, 0);
}

// Call game[name](...) with the numbers or booleans given: "i" an integer, "b" a boolean.
static void notify(const char *name, const char *kinds, int a, int b, int c)
{
    lua_State *L = g.L;
    if (g.failed || !get_callback(L, name))
        return;
    int vals[3] = { a, b, c };
    int n = (int)strlen(kinds);
    for (int i = 0; i < n; i++) {
        if (kinds[i] == 'b')
            lua_pushboolean(L, vals[i]);
        else
            lua_pushinteger(L, vals[i]);
    }
    call(L, n, 0);
}

static void notify_key(const char *name, uint8_t hid)
{
    lua_State *L = g.L;
    if (g.failed || !get_callback(L, name))
        return;
    lua_pushstring(L, lgame_key_name(hid));
    call(L, 1, 0);
}

static void cb_event(const game_event *ev, void *user)
{
    (void)user;
    lua_State *L = g.L;
    lgame_input_event(ev);
    switch (ev->type) {
    case GAME_EV_KEY_DOWN:
        notify_key("keypressed", ev->key);
        break;
    case GAME_EV_KEY_UP:
        notify_key("keyreleased", ev->key);
        break;
    case GAME_EV_MOUSE_DOWN:
        notify("mousepressed", "iii", ev->x, ev->y, ev->button + 1);
        break;
    case GAME_EV_MOUSE_UP:
        notify("mousereleased", "iii", ev->x, ev->y, ev->button + 1);
        break;
    case GAME_EV_MOUSE_MOVE:
        notify("mousemoved", "ii", ev->x, ev->y, 0);
        break;
    case GAME_EV_WHEEL:
        notify("wheelmoved", "i", ev->button, 0, 0);
        break;
    case GAME_EV_FOCUS:
        notify("focus", "b", ev->focus, 0, 0);
        break;
    case GAME_EV_QUIT:
        // quit() returning true keeps the game running.
        if (!g.failed && get_callback(L, "quit")) {
            if (!call(L, 0, 1))
                break;
            bool stay = lua_toboolean(L, -1);
            lua_pop(L, 1);
            if (stay)
                break;
        }
        game_quit();
        break;
    default:   // EXPOSE: every frame is drawn whole
        break;
    }
}

// ---- game.run ----

// The script's name without folder and ".lua", for the window's title.
static void default_title(lua_State *L, char *out, size_t size)
{
    snprintf(out, size, "game");
    lua_getglobal(L, "arg");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, 0);
        const char *path = lua_tostring(L, -1);
        if (path && *path) {
            const char *slash = strrchr(path, '/');
            snprintf(out, size, "%s", slash ? slash + 1 : path);
            size_t n = strlen(out);
            if (n > 4 && strcmp(out + n - 4, ".lua") == 0)
                out[n - 4] = '\0';
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

// Fill the table at the top with the defaults, call game.conf(t) on it.
// Returns false (error remembered) when conf failed.
static bool read_conf(lua_State *L)
{
    char title[64];
    default_title(L, title, sizeof title);
    lua_newtable(L);
    lua_pushstring(L, title);
    lua_setfield(L, -2, "title");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "fullscreen");
    lua_pushinteger(L, 60);
    lua_setfield(L, -2, "fps");
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "toggle");
    if (get_callback(L, "conf")) {
        lua_pushvalue(L, -2);
        if (!call(L, 1, 0))
            return false;
    }
    return true;
}

static int run(lua_State *L)
{
    if (g.running)
        return luaL_error(L, "game.run: a game is running already");
    g.failed = false;
    int top = lua_gettop(L);
    if (!read_conf(L)) {
        lua_getfield(L, LUA_REGISTRYINDEX, ERROR_KEY);
        return lua_error(L);
    }
    lua_getfield(L, top + 1, "title");
    lua_getfield(L, top + 1, "fullscreen");
    lua_getfield(L, top + 1, "fps");
    lua_getfield(L, top + 1, "toggle");
    const char *title = luaL_checkstring(L, -4);
    bool fullscreen = lua_toboolean(L, -3);
    lua_Integer fps = luaL_checkinteger(L, -2);
    luaL_argcheck(L, fps >= 1 && fps <= 60, 1, "game.conf: fps must be 1-60");
    game_set_toggle(lua_toboolean(L, -1));

    if (game_open(title, fullscreen ? GAME_FULLSCREEN : 0) < 0)
        return luaL_error(L, "game.run: %s", strerror(errno));
    g.running = true;
    g.L = L;
    g.fps = (int)fps;
    game_set_fps(g.fps);
    lgame_graphics_reset();
    lgame_input_reset();

    int result = 0;
    if (get_callback(L, "load"))
        call(L, 0, 0);
    if (!g.failed) {
        game_callbacks cb = { .update = cb_update, .draw = cb_draw, .event = cb_event };
        if (game_run(&cb, NULL) < 0)
            result = errno;
    }
    game_close();
    g.running = false;
    g.generation++;
    g.L = NULL;

    if (g.failed) {
        lua_getfield(L, LUA_REGISTRYINDEX, ERROR_KEY);
        lua_pushnil(L);
        lua_setfield(L, LUA_REGISTRYINDEX, ERROR_KEY);
        return lua_error(L);
    }
    if (result)
        return luaL_error(L, "game.run: %s", strerror(result));
    return 0;
}

// ---- game.timer, game.window, game.event ----

static int timer_get_fps(lua_State *L)
{
    lua_pushinteger(L, game_fps());
    return 1;
}

static int timer_get_time(lua_State *L)
{
    lua_pushnumber(L, game_ticks() / 1000.0);
    return 1;
}

static int timer_get_delta(lua_State *L)
{
    lua_pushnumber(L, 1.0 / g.fps);
    return 1;
}

static int window_set_fullscreen(lua_State *L)
{
    luaL_checkany(L, 1);
    bool on = lua_toboolean(L, 1);
    if (!g.running) {
        lua_pushnil(L);
        lua_pushstring(L, "no game is running");
        return 2;
    }
    if (game_fullscreen(on) < 0) {
        lua_pushnil(L);
        lua_pushstring(L, strerror(errno));
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int window_get_fullscreen(lua_State *L)
{
    lua_pushboolean(L, game_is_fullscreen());
    return 1;
}

static int event_quit(lua_State *L)
{
    (void)L;
    game_quit();
    return 0;
}

static void add_table(lua_State *L, const char *name, const luaL_Reg *fns)
{
    lua_newtable(L);
    luaL_setfuncs(L, fns, 0);
    lua_setfield(L, -2, name);
}

int luaopen_game(lua_State *L)
{
    static const luaL_Reg timer_fns[] = {
        { "getFPS", timer_get_fps }, { "getTime", timer_get_time },
        { "getDelta", timer_get_delta }, { NULL, NULL },
    };
    static const luaL_Reg window_fns[] = {
        { "setFullscreen", window_set_fullscreen },
        { "getFullscreen", window_get_fullscreen }, { NULL, NULL },
    };
    static const luaL_Reg event_fns[] = { { "quit", event_quit }, { NULL, NULL } };
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, MODULE_KEY);
    lua_pushcfunction(L, run);
    lua_setfield(L, -2, "run");
    lgame_open_graphics(L);
    lua_setfield(L, -2, "graphics");
    lgame_open_keyboard(L);
    lua_setfield(L, -2, "keyboard");
    lgame_open_mouse(L);
    lua_setfield(L, -2, "mouse");
    lgame_open_audio(L);
    lua_setfield(L, -2, "audio");
    add_table(L, "timer", timer_fns);
    add_table(L, "window", window_fns);
    add_table(L, "event", event_fns);
    return 1;
}
