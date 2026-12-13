// Host tests of the Lua binding of the widget library (task 9.2.14): runs the Lua
// scripts named on the command line against the fake window manager of the
// library's own tests (sdk/ui/test/fake_backend.h), which a script drives through
// the global table `fake`. `require 'ui'` finds luaopen_ui directly.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#include "fake_backend.h"

int luaopen_ui(lua_State *L);

// The image slots of the WM client (not linked in these tests): stubs that log.
static char image_log[4096];
static bool slot_used[64];

static void image_note(const char *fmt, int a)
{
    size_t n = strlen(image_log);
    snprintf(image_log + n, sizeof image_log - n, fmt, a);
}

int wm_image_alloc(void)
{
    for (int i = 0; i < 64; i++) {
        if (!slot_used[i]) {
            slot_used[i] = true;
            image_note("alloc %d\n", i);
            return i;
        }
    }
    return -1;
}

int wm_image_free(int slot)
{
    slot_used[slot] = false;
    image_note("free %d\n", slot);
    return 0;
}

int wm_upload(int slot, const void *file, size_t n)
{
    (void)file;
    char line[48];
    snprintf(line, sizeof line, "upload %d %zu\n", slot, n);
    strncat(image_log, line, sizeof image_log - strlen(image_log) - 1);
    return 0;
}

static int f_images(lua_State *L)
{
    bool clear = lua_toboolean(L, 1);
    lua_pushstring(L, image_log);
    if (clear)
        image_log[0] = '\0';
    return 1;
}

static int f_reset(lua_State *L)
{
    (void)L;
    fake_reset();
    return 0;
}

static int f_log(lua_State *L)
{
    lua_pushstring(L, fake_log());
    return 1;
}

static int f_clear(lua_State *L)
{
    (void)L;
    fake_clear();
    return 0;
}

static int f_count(lua_State *L)
{
    lua_pushinteger(L, fake_count(luaL_checkstring(L, 1)));
    return 1;
}

static int f_press(lua_State *L)
{
    fake_press_mods((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2),
                    (int)luaL_checkinteger(L, 3), (int)luaL_checkinteger(L, 4),
                    lua_toboolean(L, 5), (unsigned)luaL_optinteger(L, 6, 0));
    return 0;
}

static int f_press_double(lua_State *L)
{
    fake_press_double((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2),
                      (int)luaL_checkinteger(L, 3), (int)luaL_checkinteger(L, 4));
    return 0;
}

static int f_move(lua_State *L)
{
    fake_move((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2),
              (int)luaL_checkinteger(L, 3), (unsigned)luaL_optinteger(L, 4, 0));
    return 0;
}

static int f_key(lua_State *L)
{
    fake_key((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2),
             (uint32_t)luaL_optinteger(L, 3, 0), (unsigned)luaL_optinteger(L, 4, 0),
             lua_isnoneornil(L, 5) ? true : lua_toboolean(L, 5));
    return 0;
}

static int f_wm(lua_State *L)
{
    fake_wm((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2));
    return 0;
}

static int f_menu(lua_State *L)
{
    fake_push(&(wm_event){ .type = WM_EV_MENU, .window = (uint16_t)luaL_checkinteger(L, 1),
                           .menu = { (uint16_t)luaL_checkinteger(L, 1),
                                     (uint16_t)luaL_checkinteger(L, 2) } });
    return 0;
}

static int f_popup_done(lua_State *L)
{
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE, .window = (uint16_t)luaL_checkinteger(L, 1),
                           .popup_done = { (uint16_t)luaL_checkinteger(L, 1), lua_toboolean(L, 2),
                                           (uint16_t)luaL_optinteger(L, 3, 0) } });
    return 0;
}

static int f_focus(lua_State *L)
{
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = (uint16_t)luaL_checkinteger(L, 1),
                           .focus_in = lua_toboolean(L, 2) });
    return 0;
}

static int f_geometry(lua_State *L)
{
    fake_geometry((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2),
                  (int)luaL_checkinteger(L, 3), (int)luaL_checkinteger(L, 4),
                  (int)luaL_checkinteger(L, 5));
    return 0;
}

static int f_advance(lua_State *L)
{
    fake_advance((long)luaL_checkinteger(L, 1));
    return 0;
}

static int f_clip(lua_State *L)
{
    lua_pushstring(L, fake_clip());
    return 1;
}

static int f_clip_put(lua_State *L)
{
    fake_clip_put((uint8_t)luaL_checkinteger(L, 1), luaL_checkstring(L, 2));
    return 0;
}

static int f_fail_next_event(lua_State *L)
{
    fake_fail_next_event((int)luaL_checkinteger(L, 1));
    return 0;
}

// Pipes for the fd-watch tests (watch.lua): thin wrappers over the host's calls.
static int f_pipe(lua_State *L)
{
    int fds[2];
    if (pipe(fds) < 0)
        return luaL_error(L, "pipe failed");
    lua_pushinteger(L, fds[0]);
    lua_pushinteger(L, fds[1]);
    return 2;
}

static int f_write(lua_State *L)
{
    size_t n;
    const char *s = luaL_checklstring(L, 2, &n);
    lua_pushinteger(L, write((int)luaL_checkinteger(L, 1), s, n));
    return 1;
}

static int f_read(lua_State *L)
{
    char buf[256];
    ssize_t n = read((int)luaL_checkinteger(L, 1), buf, sizeof buf);
    lua_pushlstring(L, buf, n > 0 ? (size_t)n : 0);
    return 1;
}

static int f_close(lua_State *L)
{
    lua_pushinteger(L, close((int)luaL_checkinteger(L, 1)));
    return 1;
}

static const luaL_Reg fake_functions[] = {
    { "pipe", f_pipe }, { "write", f_write }, { "read", f_read }, { "close", f_close },
    { "reset", f_reset }, { "log", f_log }, { "clear", f_clear }, { "count", f_count },
    { "press", f_press }, { "press_double", f_press_double }, { "move", f_move },
    { "key", f_key }, { "images", f_images }, { "menu", f_menu }, { "popup_done", f_popup_done }, { "focus", f_focus }, { "wm", f_wm }, { "geometry", f_geometry }, { "advance", f_advance },
    { "clip", f_clip }, { "clip_put", f_clip_put }, { "fail_next_event", f_fail_next_event },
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
        luaL_requiref(L, "ui", luaopen_ui, 1);
        lua_pop(L, 1);
        luaL_newlib(L, fake_functions);
        lua_pushinteger(L, WM_EV_CLOSE_REQUESTED);
        lua_setfield(L, -2, "EV_CLOSE_REQUESTED");
        lua_pushinteger(L, WM_EV_LOST);
        lua_setfield(L, -2, "EV_LOST");
        lua_setglobal(L, "fake");
        fake_reset();
        lua_pushcfunction(L, traceback);
        if (luaL_loadfile(L, argv[i]) != LUA_OK || lua_pcall(L, 0, 0, 1) != LUA_OK) {
            fprintf(stderr, "%s: %s\n", argv[i], lua_tostring(L, -1));
            failed++;
        } else {
            printf("test_lui: %s passed\n", argv[i]);
        }
        lua_close(L);
    }
    return failed != 0;
}
