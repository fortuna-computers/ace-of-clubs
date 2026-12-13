// ui.watch: the loop (ui.run, dispatch, every nested loop) also serves the
// script's own fds, through the C library's ui_watch_fd. A watch object's user
// values are its target (1) and its handler (2); the registry table keeps every
// active watch alive by its pointer, so the loop owns it like a widget.
#include <poll.h>
#include <string.h>

#include "lui.h"

#define WATCH_META "ace.ui.watch"

typedef struct {
    int id;                 // the C library's watch id (changes when events change)
    int fd;                 // read once, at ui.watch
    short events;           // POLLIN | POLLOUT
    bool active;
} lui_watch;

static const char watches_key;  // registry: lightuserdata (the watch) -> watch userdata
static const char refire_key;   // registry: the watch the armed re-fire timer will call
static int refire_timer = -1;   // the armed 0 ms timer, -1 none
static bool in_hook;            // lui_watch_after_handler is running

static void watch_cb(int fd, short revents, void *user);

// ---- Registry -----------------------------------------------------------------------

static void registry_set(lua_State *L, lui_watch *w, int ud)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &watches_key);
    if (ud != 0)
        lua_pushvalue(L, ud);
    else
        lua_pushnil(L);
    lua_rawsetp(L, -2, w);
    lua_pop(L, 1);
}

// Pushes the watch userdata for w; false (nothing pushed) when it is gone.
static bool registry_push(lua_State *L, lui_watch *w)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &watches_key);
    lua_rawgetp(L, -1, w);
    lua_remove(L, -2);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    return true;
}

static void deactivate(lua_State *L, lui_watch *w)
{
    if (!w->active)
        return;
    ui_unwatch_fd(w->id);
    w->active = false;
    registry_set(L, w, 0);
}

// ---- Arguments ----------------------------------------------------------------------

// 'r', 'w', 'rw' or 'wr' -> poll bits; anything else raises.
static short parse_events(lua_State *L, int idx)
{
    if (lua_type(L, idx) != LUA_TSTRING)
        luaL_error(L, "ui.watch: events must be a string of 'r' and 'w', not a %s",
                   luaL_typename(L, idx));
    const char *s = lua_tostring(L, idx);
    short bits = 0;
    for (const char *p = s; *p != '\0'; p++) {
        short b = *p == 'r' ? POLLIN : *p == 'w' ? POLLOUT : 0;
        if (b == 0 || (bits & b))
            luaL_error(L, "ui.watch: bad events '%s' (use 'r', 'w' or 'rw')", s);
        bits |= b;
    }
    if (bits == 0)
        luaL_error(L, "ui.watch: bad events '' (use 'r', 'w' or 'rw')");
    return bits;
}

// The fd of a target: an integer, or the result of its getfd (LuaSocket, ssl) or
// fileno (posix.fd) method.
static int target_fd(lua_State *L, int idx)
{
    int t = lua_type(L, idx);
    if (t == LUA_TNUMBER && lua_isinteger(L, idx)) {
        lua_Integer fd = lua_tointeger(L, idx);
        if (fd < 0 || fd > 0x7fffffff)
            luaL_error(L, "ui.watch: fd %d is not valid", (int)fd);
        return (int)fd;
    }
    if (t == LUA_TTABLE || t == LUA_TUSERDATA) {
        const char *names[] = { "getfd", "fileno" };
        for (int i = 0; i < 2; i++) {
            if (lua_getfield(L, idx, names[i]) == LUA_TNIL) {
                lua_pop(L, 1);
                continue;
            }
            lua_pushvalue(L, idx);
            lua_call(L, 1, 1);
            int isint;   // LuaSocket's getfd returns a float
            lua_Integer fd = lua_tointegerx(L, -1, &isint);
            if (!isint || lua_type(L, -1) != LUA_TNUMBER)
                luaL_error(L, "ui.watch: the target's %s returned a %s, not an fd", names[i],
                           luaL_typename(L, -1));
            lua_pop(L, 1);
            if (fd < 0 || fd > 0x7fffffff)
                luaL_error(L, "ui.watch: the target's %s returned %d (closed?)", names[i],
                           (int)fd);
            return (int)fd;
        }
    }
    return luaL_error(L, "ui.watch: the target must be an fd, a posix.fd or a socket, not a %s",
                      luaL_typename(L, idx));
}

// ---- ui.watch and the object ----------------------------------------------------------

int lui_l_watch(lua_State *L)
{
    luaL_checkany(L, 1);
    short events = parse_events(L, 2);
    if (lua_type(L, 3) != LUA_TFUNCTION)
        luaL_error(L, "ui.watch: the handler must be a function, not a %s", luaL_typename(L, 3));
    int fd = target_fd(L, 1);
    lui_ensure_init(L, "ui.watch");
    lui_watch *w = lua_newuserdatauv(L, sizeof *w, 2);
    *w = (lui_watch){ .id = -1, .fd = fd, .events = events, .active = false };
    luaL_setmetatable(L, WATCH_META);
    lua_pushvalue(L, 1);
    lua_setiuservalue(L, -2, 1);
    lua_pushvalue(L, 3);
    lua_setiuservalue(L, -2, 2);
    w->id = ui_watch_fd(fd, events, watch_cb, w);
    if (w->id < 0)
        lui_fail(L, "watch");
    w->active = true;
    registry_set(L, w, lua_gettop(L));
    return 1;
}

static int watch_cancel(lua_State *L)
{
    deactivate(L, luaL_checkudata(L, 1, WATCH_META));
    return 0;
}

static void push_events(lua_State *L, short bits)
{
    char s[3];
    int n = 0;
    if (bits & POLLIN)
        s[n++] = 'r';
    if (bits & POLLOUT)
        s[n++] = 'w';
    lua_pushlstring(L, s, (size_t)n);
}

static int watch_index(lua_State *L)
{
    lui_watch *w = luaL_checkudata(L, 1, WATCH_META);
    const char *k = luaL_checkstring(L, 2);
    if (strcmp(k, "target") == 0)
        lua_getiuservalue(L, 1, 1);
    else if (strcmp(k, "events") == 0)
        push_events(L, w->events);
    else if (strcmp(k, "active") == 0)
        lua_pushboolean(L, w->active);
    else if (strcmp(k, "cancel") == 0)
        lua_pushcfunction(L, watch_cancel);
    else
        luaL_error(L, "ui.watch: a watch has no field '%s'", k);
    return 1;
}

static int watch_newindex(lua_State *L)
{
    lui_watch *w = luaL_checkudata(L, 1, WATCH_META);
    const char *k = luaL_checkstring(L, 2);
    if (strcmp(k, "events") != 0)
        luaL_error(L, "ui.watch: field '%s' of a watch can't be set", k);
    short events = parse_events(L, 3);
    w->events = events;
    if (!w->active)
        return 0;
    // The C library has no "modify": watch again with the new mask.
    ui_unwatch_fd(w->id);
    w->id = ui_watch_fd(w->fd, events, watch_cb, w);
    if (w->id < 0) {
        w->active = false;
        registry_set(L, w, 0);
        lui_fail(L, "watch");
    }
    return 0;
}

static int watch_tostring(lua_State *L)
{
    lui_watch *w = luaL_checkudata(L, 1, WATCH_META);
    lua_pushfstring(L, "ui.watch (fd %d%s)", w->fd, w->active ? "" : ", inactive");
    return 1;
}

// ---- The loop's calls -----------------------------------------------------------------

// Calls fn(watch, ev) for the watch userdata on the top (popped).
static void call_handler(lua_State *L, const char *ev)
{
    int ud = lua_gettop(L);
    lua_getiuservalue(L, ud, 2);
    lua_pushvalue(L, ud);
    lua_pushstring(L, ev);
    lui_pcall_handler(L, 2);
    lua_pop(L, 1);
}

static void watch_cb(int fd, short revents, void *user)
{
    lua_State *L = lui_cur;
    lui_watch *w = user;
    int top = lua_gettop(L);
    if (!registry_push(L, w))
        return;
    if (revents & POLLNVAL) {
        deactivate(L, w);
        lua_pushfstring(L, "ui.watch: fd %d was closed while watched (cancel the watch first)", fd);
        lui_set_pending(L);
        lua_settop(L, top);
        return;
    }
    char ev[5];
    int n = 0;
    if (revents & POLLIN)
        ev[n++] = 'r';
    if (revents & POLLOUT)
        ev[n++] = 'w';
    if (revents & POLLHUP)
        ev[n++] = 'h';
    if (revents & POLLERR)
        ev[n++] = 'e';
    ev[n] = '\0';
    if (n == 0) {
        lua_settop(L, top);
        return;
    }
    lua_pushvalue(L, -1);
    call_handler(L, ev);
    // A hang-up or error with nothing left to read ends the watch (decision 6).
    if ((revents & (POLLHUP | POLLERR)) && !(revents & POLLIN))
        deactivate(L, w);
    lua_settop(L, top);
}

static void refire_cb(int id, void *user)
{
    (void)id;
    (void)user;
    lua_State *L = lui_cur;
    int top = lua_gettop(L);
    refire_timer = -1;
    lua_rawgetp(L, LUA_REGISTRYINDEX, &refire_key);
    lua_pushnil(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &refire_key);
    lui_watch *w = luaL_testudata(L, -1, WATCH_META);
    if (w != NULL && w->active && (w->events & POLLIN))
        call_handler(L, "r");   // its return runs the check again: the next dirty one
    else
        lui_watch_after_handler(L);   // canceled meanwhile: look for another
    lua_settop(L, top);
}

// target:dirty() for the target at index 1: pushes the result as a boolean.
static int check_dirty(lua_State *L)
{
    int t = lua_type(L, 1);
    bool dirty = false;
    if ((t == LUA_TTABLE || t == LUA_TUSERDATA) && lua_getfield(L, 1, "dirty") != LUA_TNIL) {
        lua_pushvalue(L, 1);
        lua_call(L, 1, 1);
        dirty = lua_toboolean(L, -1);
    }
    lua_pushboolean(L, dirty);
    return 1;
}

// After any Lua handler: data a target buffered itself (LuaSocket reads ahead)
// leaves the fd "not readable", so the first active 'r' watch whose target is
// dirty fires again from a 0 ms timer, before the loop sleeps.
void lui_watch_after_handler(lua_State *L)
{
    if (in_hook || refire_timer >= 0 || lui_has_pending(L))
        return;
    in_hook = true;
    int top = lua_gettop(L);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &watches_key);
    int tab = lua_gettop(L);
    lua_pushnil(L);
    while (lua_next(L, tab) != 0) {
        int ud = lua_gettop(L);
        lui_watch *w = lua_touserdata(L, ud);
        if (w->active && (w->events & POLLIN)) {
            lua_pushcfunction(L, lui_traceback);
            lua_pushcfunction(L, check_dirty);
            lua_getiuservalue(L, ud, 1);
            if (lua_pcall(L, 1, 1, ud + 1) != LUA_OK) {
                lui_set_pending(L);
                break;
            }
            if (lua_toboolean(L, -1)) {
                int id = ui_timer(0, false, refire_cb, NULL);
                if (id >= 0) {
                    refire_timer = id;
                    lua_pushvalue(L, ud);
                    lua_rawsetp(L, LUA_REGISTRYINDEX, &refire_key);
                }
                break;
            }
        }
        lua_settop(L, ud - 1);   // keep the key for lua_next
    }
    lua_settop(L, top);
    in_hook = false;
}

// ---- Exit and setup --------------------------------------------------------------------

void lui_reset_watches(lua_State *L)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &watches_key);
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        lui_watch *w = lua_touserdata(L, -1);
        w->active = false;   // ui_exit already dropped the C watches
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &watches_key);
    lua_pushnil(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &refire_key);
    refire_timer = -1;
}

void lui_watches_lost(void)
{
    refire_timer = -1;
    in_hook = false;
}

void lui_open_watches(lua_State *L)
{
    if (luaL_newmetatable(L, WATCH_META)) {
        lua_pushcfunction(L, watch_index);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, watch_newindex);
        lua_setfield(L, -2, "__newindex");
        lua_pushcfunction(L, watch_tostring);
        lua_setfield(L, -2, "__tostring");
    }
    lua_pop(L, 1);
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &watches_key);
    refire_timer = -1;
    in_hook = false;
}
