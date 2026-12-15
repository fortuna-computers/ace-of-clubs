// game.graphics (task 9.17g1): the drawing state (a color 0-15 and a
// background color), shapes, text, images and quads, over the library's
// game_* calls. Colors are palette indexes, not LÖVE's floats.
#include <errno.h>
#include <math.h>
#include <string.h>

#include "lgame.h"

#define IMAGE_META "ace.game.image"
#define QUAD_META "ace.game.quad"
#define COORD_MAX 32767        // the card's coordinates are 16 bits

static uint8_t fg_color = 15;
static uint8_t bg_color = 0;

void lgame_graphics_reset(void)
{
    fg_color = 15;
    bg_color = 0;
}

static void need_running(lua_State *L)
{
    if (!lgame_running())
        luaL_error(L, "game.graphics: nothing to draw on: call game.run() first");
}

static int coord(lua_State *L, int idx)
{
    double v = floor(luaL_checknumber(L, idx));
    if (v > COORD_MAX)
        return COORD_MAX;
    if (v < -COORD_MAX)
        return -COORD_MAX;
    return (int)v;
}

static uint8_t color(lua_State *L, int idx)
{
    lua_Integer c = luaL_checkinteger(L, idx);
    luaL_argcheck(L, c >= 0 && c <= 15, idx, "color must be 0-15");
    return (uint8_t)c;
}

static bool filled(lua_State *L, int idx)
{
    return luaL_checkoption(L, idx, NULL, (const char *const[]){ "fill", "line", NULL }) == 0;
}

// ---- state ----

static int g_set_color(lua_State *L)
{
    fg_color = color(L, 1);
    return 0;
}

static int g_get_color(lua_State *L)
{
    lua_pushinteger(L, fg_color);
    return 1;
}

static int g_set_background(lua_State *L)
{
    bg_color = color(L, 1);
    return 0;
}

static int g_get_dimensions(lua_State *L)
{
    lua_pushinteger(L, GAME_W);
    lua_pushinteger(L, GAME_H);
    return 2;
}

// ---- shapes and text ----

static int g_clear(lua_State *L)
{
    uint8_t c = lua_isnoneornil(L, 1) ? bg_color : color(L, 1);
    need_running(L);
    game_clear(c);
    return 0;
}

static int g_rectangle(lua_State *L)
{
    bool fill = filled(L, 1);
    int x = coord(L, 2), y = coord(L, 3), w = coord(L, 4), h = coord(L, 5);
    need_running(L);
    game_rect(x, y, w, h, fg_color, fill);
    return 0;
}

static int g_circle(lua_State *L)
{
    bool fill = filled(L, 1);
    int x = coord(L, 2), y = coord(L, 3), r = coord(L, 4);
    luaL_argcheck(L, r >= 0, 4, "radius must not be negative");
    need_running(L);
    game_circle(x, y, r, fg_color, fill);
    return 0;
}

// The numbers from first on, as x, y pairs in a temporary buffer (collected
// by the GC): returns the point count after pushing the buffer.
static int pairs(lua_State *L, int first, int min_points, const char *what)
{
    int count = lua_gettop(L) - first + 1;
    luaL_argcheck(L, count % 2 == 0, lua_gettop(L), "coordinates come in x, y pairs");
    luaL_argcheck(L, count / 2 >= min_points, first, what);
    int *xy = lua_newuserdatauv(L, (size_t)count * sizeof *xy, 0);
    for (int i = 0; i < count; i++)
        xy[i] = coord(L, first + i);
    return count / 2;
}

static int g_polygon(lua_State *L)
{
    bool fill = filled(L, 1);
    int n = pairs(L, 2, 3, "a polygon needs at least 3 points");
    need_running(L);
    game_poly(lua_touserdata(L, -1), n, fg_color, fill);
    return 0;
}

static int g_line(lua_State *L)
{
    int n = pairs(L, 1, 2, "a line needs at least 2 points");
    const int *xy = lua_touserdata(L, -1);
    need_running(L);
    for (int i = 0; i + 1 < n; i++)
        game_line(xy[2 * i], xy[2 * i + 1], xy[2 * i + 2], xy[2 * i + 3], fg_color);
    return 0;
}

static int g_points(lua_State *L)
{
    int n = pairs(L, 1, 1, "points needs at least one x, y pair");
    const int *xy = lua_touserdata(L, -1);
    need_running(L);
    for (int i = 0; i < n; i++)
        game_pixel(xy[2 * i], xy[2 * i + 1], fg_color);
    return 0;
}

static int g_print(lua_State *L)
{
    const char *s = luaL_checkstring(L, 1);
    int x = coord(L, 2), y = coord(L, 3);
    lua_Integer font = luaL_optinteger(L, 4, 0);
    luaL_argcheck(L, font >= 0 && font <= 4, 4, "font must be 0-4");
    need_running(L);
    game_text(x, y, (int)font, fg_color, GAME_TRANSPARENT, s);
    return 0;
}

static int g_scroll(lua_State *L)
{
    int dx = coord(L, 1), dy = coord(L, 2);
    uint8_t c = lua_isnoneornil(L, 3) ? bg_color : color(L, 3);
    need_running(L);
    if (game_scroll(dx, dy, c) < 0)
        return luaL_error(L, "game.graphics.scroll: %s", strerror(errno));
    return 0;
}

// ---- images and quads ----

// A handle is valid only in the run that made it: game_close frees every image.
typedef struct {
    int handle;        // 0 once released
    int generation;
    int w, h;
} limage;

typedef struct {
    int x, y, w, h;
} lquad;

static limage *check_image(lua_State *L, int idx)
{
    return luaL_checkudata(L, idx, IMAGE_META);
}

static bool alive(const limage *im)
{
    return im->handle > 0 && im->generation == lgame_generation();
}

static void release(limage *im)
{
    if (alive(im))
        game_image_free(im->handle);
    im->handle = 0;
}

static int g_new_image(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    if (!lgame_running())
        return luaL_error(L, "game.graphics.newImage: load images in game.load(), after game.run() starts");
    int h = game_image_load(path);
    if (h < 0)
        return luaL_error(L, "game.graphics.newImage: %s: %s", path, strerror(errno));
    limage *im = lua_newuserdatauv(L, sizeof *im, 0);
    *im = (limage){ .handle = h, .generation = lgame_generation() };
    luaL_setmetatable(L, IMAGE_META);
    game_image_size(h, &im->w, &im->h);
    return 1;
}

static int image_gc(lua_State *L)
{
    release(check_image(L, 1));
    return 0;
}

static int image_release(lua_State *L)
{
    release(check_image(L, 1));
    return 0;
}

static int image_width(lua_State *L)
{
    lua_pushinteger(L, check_image(L, 1)->w);
    return 1;
}

static int image_height(lua_State *L)
{
    lua_pushinteger(L, check_image(L, 1)->h);
    return 1;
}

static int image_dimensions(lua_State *L)
{
    limage *im = check_image(L, 1);
    lua_pushinteger(L, im->w);
    lua_pushinteger(L, im->h);
    return 2;
}

static int g_new_quad(lua_State *L)
{
    lquad q = { coord(L, 1), coord(L, 2), coord(L, 3), coord(L, 4) };
    luaL_argcheck(L, q.x >= 0 && q.y >= 0, 1, "a quad's corner must not be negative");
    luaL_argcheck(L, q.w > 0 && q.h > 0, 3, "a quad's size must be positive");
    lquad *p = lua_newuserdatauv(L, sizeof *p, 0);
    *p = q;
    luaL_setmetatable(L, QUAD_META);
    return 1;
}

// game.graphics.draw(image, [quad,] x, y [, opts])
static int g_draw(lua_State *L)
{
    limage *im = check_image(L, 1);
    int at = 2;
    const lquad *q = luaL_testudata(L, 2, QUAD_META);
    if (q)
        at = 3;
    int x = coord(L, at), y = coord(L, at + 1);
    unsigned flags = 0;
    bool extra = q != NULL;
    if (!lua_isnoneornil(L, at + 2)) {
        int o = at + 2;
        luaL_checktype(L, o, LUA_TTABLE);
        lua_getfield(L, o, "flipx");
        if (lua_toboolean(L, -1))
            flags |= GAME_FLIP_H;
        lua_getfield(L, o, "flipy");
        if (lua_toboolean(L, -1))
            flags |= GAME_FLIP_V;
        lua_getfield(L, o, "rotate");
        if (!lua_isnil(L, -1)) {
            lua_Integer r = luaL_checkinteger(L, -1);
            luaL_argcheck(L, r == 0 || r == 90 || r == 180 || r == 270, o,
                          "rotate must be 0, 90, 180 or 270");
            flags |= r == 90 ? GAME_ROT_90 : r == 180 ? GAME_ROT_180 : r == 270 ? GAME_ROT_270 : 0;
        }
        lua_pop(L, 3);
        extra = true;
    }
    need_running(L);
    if (!alive(im))
        return luaL_error(L, "game.graphics.draw: the image was released");
    if (extra)
        game_image_ex(x, y, im->handle, q ? q->x : 0, q ? q->y : 0, q ? q->w : 0, q ? q->h : 0, flags);
    else
        game_image(x, y, im->handle);
    return 0;
}

static void new_meta(lua_State *L, const char *name, const luaL_Reg *methods, lua_CFunction gc)
{
    luaL_newmetatable(L, name);
    if (methods) {
        lua_newtable(L);
        luaL_setfuncs(L, methods, 0);
        lua_setfield(L, -2, "__index");
    }
    if (gc) {
        lua_pushcfunction(L, gc);
        lua_setfield(L, -2, "__gc");
    }
    lua_pop(L, 1);
}

int lgame_open_graphics(lua_State *L)
{
    static const luaL_Reg image_methods[] = {
        { "getWidth", image_width }, { "getHeight", image_height },
        { "getDimensions", image_dimensions }, { "release", image_release },
        { NULL, NULL },
    };
    static const luaL_Reg fns[] = {
        { "setColor", g_set_color }, { "getColor", g_get_color },
        { "setBackgroundColor", g_set_background }, { "clear", g_clear },
        { "rectangle", g_rectangle }, { "circle", g_circle }, { "polygon", g_polygon },
        { "line", g_line }, { "points", g_points }, { "print", g_print },
        { "newImage", g_new_image }, { "newQuad", g_new_quad }, { "draw", g_draw },
        { "scroll", g_scroll }, { "getDimensions", g_get_dimensions },
        { NULL, NULL },
    };
    new_meta(L, IMAGE_META, image_methods, image_gc);
    new_meta(L, QUAD_META, NULL, NULL);
    luaL_newlib(L, fns);
    return 1;
}
