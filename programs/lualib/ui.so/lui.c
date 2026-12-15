// The `ui` module: the widget library for Lua. This file holds the module
// table's loop and utility functions; the objects are in lui_object.c.
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "lui.h"

// The state the C callbacks call Lua on: the main thread, or the thread
// that called the loop (run, dispatch, a dialog's run...) running now. Set
// only around those calls, and restored after: a coroutine that once called
// a ui function may be suspended or collected when the next callback comes.
lua_State *lui_cur;
static bool inited;                 // ui_init succeeded (and ui_exit has not run)
static const char pending_key;      // registry: the first error a handler raised
static const char timers_key;       // registry: timer id -> timer userdata

#define TIMER_META "ace.ui.timer"

typedef struct {
    int id;                         // -1: fired (once) or cancelled
    bool repeat;
} lui_timer;

void lui_fail(lua_State *L, const char *what)
{
    int err = errno;
    luaL_error(L, "ui: %s: %s", what, strerror(err));
}

void lui_ensure_init(lua_State *L, const char *what)
{
    if (inited)
        return;
    if (ui_init() < 0) {
        int err = errno;
        if (err == ENOENT)
            luaL_error(L, "%s: no window manager (%s)", what, strerror(err));
        luaL_error(L, "%s: %s", what, strerror(err));
    }
    inited = true;
}

// ---- Errors raised by handlers ----------------------------------------------------

int lui_traceback(lua_State *L)
{
    const char *msg = lua_tostring(L, 1);
    if (msg != NULL)
        luaL_traceback(L, L, msg, 1);   // other values go through as they are
    return 1;
}

// fn and nargs arguments are on the stack top. An error is kept (the first one)
// and ends the loops (ui_quit); the module function that runs them re-raises it.
void lui_set_pending(lua_State *L)
{
    if (!lui_has_pending(L)) {
        lua_pushvalue(L, -1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &pending_key);
        ui_quit();
    }
    lua_pop(L, 1);
}

bool lui_has_pending(lua_State *L)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &pending_key);
    bool have = !lua_isnil(L, -1);
    lua_pop(L, 1);
    return have;
}

void lui_pcall_handler(lua_State *L, int nargs)
{
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, lui_traceback);
    lua_insert(L, base);
    if (lua_pcall(L, nargs, 0, base) != LUA_OK)
        lui_set_pending(L);
    lua_remove(L, base);
    lui_watch_after_handler(L);
}

bool lui_pcall_result(lua_State *L, int nargs)
{
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, lui_traceback);
    lua_insert(L, base);
    bool handled = false;
    if (lua_pcall(L, nargs, 1, base) != LUA_OK) {
        lui_set_pending(L);
    } else {
        handled = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
        lua_pop(L, 1);
    }
    lua_remove(L, base);
    lui_watch_after_handler(L);
    return handled;
}

void lui_raise_pending(lua_State *L)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &pending_key);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    lua_pushnil(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &pending_key);
    lua_error(L);
}

// ---- Loop -----------------------------------------------------------------------------

static int l_init(lua_State *L)
{
    lui_ensure_init(L, "ui.init");
    return 0;
}

static int l_exit(lua_State *L)
{
    if (!inited)
        return 0;
    lua_State *saved = lui_cur;
    lui_cur = L;   // destroy callbacks run on the caller
    ui_exit();
    lui_cur = saved;
    inited = false;
    lui_reset_objects(L);
    lui_reset_watches(L);
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &timers_key);
    lui_raise_pending(L);
    return 0;
}

static int l_run(lua_State *L)
{
    lui_ensure_init(L, "ui.run");
    lua_State *saved = lui_cur;
    lui_cur = L;
    int r = ui_run();
    int err = errno;
    lui_cur = saved;
    lui_raise_pending(L);
    if (r < 0) {
        if (err == ECONNRESET)
            luaL_error(L, "ui.run: the window manager is gone");
        errno = err;
        lui_fail(L, "run");
    }
    return 0;
}

static int l_dispatch(lua_State *L)
{
    lui_ensure_init(L, "ui.dispatch");
    lua_State *saved = lui_cur;
    lui_cur = L;
    int r = ui_dispatch();
    int err = errno;
    lui_cur = saved;
    lui_raise_pending(L);
    if (r < 0) {
        if (err == ECONNRESET)
            luaL_error(L, "ui.dispatch: the window manager is gone");
        errno = err;
        lui_fail(L, "dispatch");
    }
    return 0;
}

static int l_quit(lua_State *L)
{
    (void)L;
    ui_quit();
    return 0;
}

static int l_fd(lua_State *L)
{
    int fd = ui_fd();
    if (fd < 0)
        lua_pushnil(L);
    else
        lua_pushinteger(L, fd);
    return 1;
}

static int l_next_timeout(lua_State *L)
{
    int ms = ui_next_timeout();
    if (ms < 0)
        lua_pushnil(L);
    else
        lua_pushinteger(L, ms);
    return 1;
}

// ---- Timers ---------------------------------------------------------------------------------

static void timer_cb(int id, void *user)
{
    (void)user;
    lua_State *L = lui_cur;
    int top = lua_gettop(L);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &timers_key);
    lua_rawgeti(L, -1, id);
    if (lua_isnil(L, -1)) {
        lua_settop(L, top);
        return;
    }
    int ud = lua_gettop(L);
    lui_timer *t = lua_touserdata(L, ud);
    lua_getiuservalue(L, ud, 1);
    if (!t->repeat) {   // gone before the handler runs: it may start new timers
        t->id = -1;
        lua_pushnil(L);
        lua_rawseti(L, top + 1, id);
    }
    lua_pushvalue(L, ud);
    lui_pcall_handler(L, 1);
    lua_settop(L, top);
}

static int l_timer(lua_State *L)
{
    lua_Integer ms = lui_arg_int(L, 1, "ms");
    luaL_checktype(L, 2, LUA_TFUNCTION);
    bool repeat = lua_toboolean(L, 3);
    if (ms < 0 || ms > 0x7fffffff)
        luaL_error(L, "ui.timer: ms out of range");
    lui_ensure_init(L, "ui.timer");
    int id = ui_timer((int)ms, repeat, timer_cb, NULL);
    if (id < 0)
        lui_fail(L, "timer");
    lui_timer *t = lua_newuserdatauv(L, sizeof *t, 1);
    t->id = id;
    t->repeat = repeat;
    luaL_setmetatable(L, TIMER_META);
    lua_pushvalue(L, 2);
    lua_setiuservalue(L, -2, 1);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &timers_key);
    lua_pushvalue(L, -2);
    lua_rawseti(L, -2, id);
    lua_pop(L, 1);
    return 1;
}

static int timer_cancel(lua_State *L)
{
    lui_timer *t = luaL_checkudata(L, 1, TIMER_META);
    bool was = t->id >= 0;
    if (was) {
        ui_timer_cancel(t->id);
        lua_rawgetp(L, LUA_REGISTRYINDEX, &timers_key);
        lua_pushnil(L);
        lua_rawseti(L, -2, t->id);
        t->id = -1;
    }
    lua_pushboolean(L, was);
    return 1;
}

static int timer_active(lua_State *L)
{
    lui_timer *t = luaL_checkudata(L, 1, TIMER_META);
    lua_pushboolean(L, t->id >= 0);
    return 1;
}

// ---- Clipboard and theme ------------------------------------------------------------------------

static int l_clipboard(lua_State *L)
{
    lui_ensure_init(L, "ui.clipboard");
    char *s = ui_clip_text();
    if (s == NULL)
        lui_fail(L, "clipboard");
    lua_pushstring(L, s);
    free(s);
    return 1;
}

static int l_set_clipboard(lua_State *L)
{
    size_t n;
    const char *s = lui_arg_str(L, 1, "text");
    n = lua_rawlen(L, 1);
    lui_ensure_init(L, "ui.set_clipboard");
    if (ui_clip_set_text(s, n) < 0)
        lui_fail(L, "set_clipboard");
    return 0;
}

static const char *const role_names[] = { "face", "text", "text_disabled", "edge", "bevel_light",
                                          "bevel_dark", "field", "field_text", "highlight",
                                          "highlight_text", "focus", NULL };
static const int role_values[] = { UI_COLOR_FACE, UI_COLOR_TEXT, UI_COLOR_TEXT_DISABLED,
                                   UI_COLOR_EDGE, UI_COLOR_BEVEL_LIGHT, UI_COLOR_BEVEL_DARK,
                                   UI_COLOR_FIELD, UI_COLOR_FIELD_TEXT, UI_COLOR_HIGHLIGHT,
                                   UI_COLOR_HIGHLIGHT_TEXT, UI_COLOR_FOCUS };

int lui_role(const char *name)
{
    for (int i = 0; role_names[i] != NULL; i++) {
        if (strcmp(role_names[i], name) == 0)
            return role_values[i];
    }
    return -1;
}

// A palette index 0-15, or a role name (resolved by the theme).
int lui_color_arg(lua_State *L, int idx)
{
    if (lua_type(L, idx) == LUA_TSTRING) {
        int role = lui_role(lua_tostring(L, idx));
        if (role < 0)
            luaL_error(L, "ui: unknown color role '%s'", lua_tostring(L, idx));
        int c = ui_color(role);
        if (c < 0)
            lui_fail(L, "color");
        return c;
    }
    lua_Integer c = lui_arg_int(L, idx, "color");
    if (c < 0 || c > 15)
        luaL_error(L, "ui: color %d is not a palette index (0-15)", (int)c);
    return (int)c;
}

static int l_color(lua_State *L)
{
    int role = role_values[lui_arg_enum(L, 1, "role", role_names)];
    lui_ensure_init(L, "ui.color");
    int c = ui_color(role);
    if (c < 0)
        lui_fail(L, "color");
    lua_pushinteger(L, c);
    return 1;
}

static int l_window(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lui_construct(L, &lui_kind_window, NULL, 1);
    return 1;
}

// ---- Module -------------------------------------------------------------------------------------------

// The module's state in the registry: Lua closing it ends the library.
static int state_gc(lua_State *L)
{
    if (inited) {
        lui_cur = L;
        ui_exit();
        inited = false;
        lui_watches_lost();
    }
    return 0;
}

static const luaL_Reg functions[] = {
    { "init", l_init }, { "exit", l_exit }, { "run", l_run }, { "quit", l_quit },
    { "dispatch", l_dispatch }, { "fd", l_fd }, { "next_timeout", l_next_timeout },
    { "timer", l_timer }, { "clipboard", l_clipboard }, { "set_clipboard", l_set_clipboard },
    { "color", l_color }, { "window", l_window }, { "watch", lui_l_watch },
    { NULL, NULL },
};

int luaopen_ui(lua_State *L)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_MAINTHREAD);
    lui_cur = lua_tothread(L, -1);   // never collected while the state lives
    lua_pop(L, 1);
    lui_open_objects(L);
    lui_open_watches(L);
    if (luaL_newmetatable(L, TIMER_META)) {
        lua_pushvalue(L, -1);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, timer_cancel);
        lua_setfield(L, -2, "cancel");
        lua_pushcfunction(L, timer_active);
        lua_setfield(L, -2, "active");
    }
    lua_pop(L, 1);
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &timers_key);
    lua_newuserdatauv(L, 1, 0);   // the sentinel whose __gc runs at lua_close
    lua_newtable(L);
    lua_pushcfunction(L, state_gc);
    lua_setfield(L, -2, "__gc");
    lua_setmetatable(L, -2);
    lua_setfield(L, LUA_REGISTRYINDEX, "ace.ui.state");
    luaL_newlib(L, functions);
    lui_open_dialogs(L);
    lui_open_images(L);
    return 1;
}
