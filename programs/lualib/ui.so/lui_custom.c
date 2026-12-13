// Widgets written in Lua: a proc that hands each message to the handler in
// the widget's user value (key LUI_MSG_BASE + message). A handler that returns
// true has handled the message; any other result runs the default. And the
// drawing methods, valid inside onpaint.
#include <string.h>

#include "lui.h"

// ---- Message arguments ------------------------------------------------------------

static void push_mods(lua_State *L, unsigned mods)
{
    lua_createtable(L, 0, 4);
    lua_pushboolean(L, mods & UI_MOD_SHIFT);
    lua_setfield(L, -2, "shift");
    lua_pushboolean(L, mods & UI_MOD_CTRL);
    lua_setfield(L, -2, "ctrl");
    lua_pushboolean(L, mods & UI_MOD_ALT);
    lua_setfield(L, -2, "alt");
    lua_pushboolean(L, mods & UI_MOD_SUPER);
    lua_setfield(L, -2, "super");
}

static void push_mouse(lua_State *L, int msg, const ui_mouse *m)
{
    static const char *const buttons[] = { "left", "right", "middle" };
    lua_createtable(L, 0, 8);
    lua_pushinteger(L, m->x);
    lua_setfield(L, -2, "x");
    lua_pushinteger(L, m->y);
    lua_setfield(L, -2, "y");
    if (msg == UI_MSG_MOUSE_DOWN || msg == UI_MSG_MOUSE_UP) {
        lua_pushstring(L, m->button >= 0 && m->button < 3 ? buttons[m->button] : "left");
        lua_setfield(L, -2, "button");
    }
    lua_createtable(L, 0, 3);
    for (int i = 0; i < 3; i++) {
        lua_pushboolean(L, (m->buttons >> i) & 1);
        lua_setfield(L, -2, buttons[i]);
    }
    lua_setfield(L, -2, "buttons");
    push_mods(L, m->mods);
    lua_setfield(L, -2, "mods");
    if (msg == UI_MSG_MOUSE_UP) {
        lua_pushboolean(L, m->inside);
        lua_setfield(L, -2, "inside");
    }
    if (msg == UI_MSG_MOUSE_DOWN) {
        lua_pushboolean(L, m->double_click);
        lua_setfield(L, -2, "double");
    }
    if (msg == UI_MSG_WHEEL) {
        lua_pushinteger(L, m->wheel);
        lua_setfield(L, -2, "wheel");
    }
}

static void push_key(lua_State *L, const ui_key *k)
{
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, k->hid);
    lua_setfield(L, -2, "hid");
    const char *name = lui_hid_name(k->hid);
    if (name != NULL) {
        lua_pushstring(L, name);
        lua_setfield(L, -2, "key");
    } else if (k->ch > 0x20 && k->ch < 0x7f) {
        char c[2] = { (char)(k->ch >= 'A' && k->ch <= 'Z' ? k->ch + 32 : k->ch), 0 };
        lua_pushstring(L, c);
        lua_setfield(L, -2, "key");
    }
    if (k->ch != 0) {
        lua_pushstring(L, k->utf8);
        lua_setfield(L, -2, "char");
    }
    push_mods(L, k->mods);
    lua_setfield(L, -2, "mods");
}

// Pushes the arguments after the widget; the count.
static int push_args(lua_State *L, int msg, void *arg)
{
    switch (msg) {
    case UI_MSG_PAINT: {
        const ui_paint *p = arg;
        lua_createtable(L, 0, 4);
        lua_pushinteger(L, p->x);
        lua_setfield(L, -2, "x");
        lua_pushinteger(L, p->y);
        lua_setfield(L, -2, "y");
        lua_pushinteger(L, p->w);
        lua_setfield(L, -2, "w");
        lua_pushinteger(L, p->h);
        lua_setfield(L, -2, "h");
        return 1;
    }
    case UI_MSG_MOUSE_DOWN:
    case UI_MSG_MOUSE_UP:
    case UI_MSG_MOUSE_MOVE:
    case UI_MSG_WHEEL:
        push_mouse(L, msg, arg);
        return 1;
    case UI_MSG_KEY_DOWN:
    case UI_MSG_KEY_UP:
    case UI_MSG_CHAR:
        push_key(L, arg);
        return 1;
    case UI_MSG_RESIZE:
        lua_pushinteger(L, ((ui_size *)arg)->w);
        lua_pushinteger(L, ((ui_size *)arg)->h);
        return 2;
    case UI_MSG_ENABLE:
        lua_pushboolean(L, *(bool *)arg);
        return 1;
    default:
        return 0;
    }
}

static bool forwarded(int msg)
{
    switch (msg) {
    case UI_MSG_PAINT: case UI_MSG_MOUSE_DOWN: case UI_MSG_MOUSE_UP: case UI_MSG_MOUSE_MOVE:
    case UI_MSG_WHEEL: case UI_MSG_ENTER: case UI_MSG_LEAVE: case UI_MSG_KEY_DOWN:
    case UI_MSG_KEY_UP: case UI_MSG_CHAR: case UI_MSG_FOCUS_IN: case UI_MSG_FOCUS_OUT:
    case UI_MSG_RESIZE: case UI_MSG_ENABLE: case UI_MSG_THEME:
        return true;
    default:
        return false;
    }
}

static int custom_proc(ui_widget *w, int msg, void *arg)
{
    if (!forwarded(msg))
        return ui_default_proc(w, msg, arg);
    lua_State *L = lui_cur;
    int top = lua_gettop(L);
    bool handled = false;
    lui_push(L, w);   // the userdata (a custom widget is wrapped when made)
    int self = lua_gettop(L);
    lui_push_uv(L, self);
    lua_rawgeti(L, -1, LUI_MSG_BASE + msg);
    if (!lua_isnil(L, -1)) {
        lua_pushvalue(L, self);
        int n = push_args(L, msg, arg);
        handled = lui_pcall_result(L, 1 + n);
    }
    lua_settop(L, top);
    if (msg == UI_MSG_PAINT)
        return 1;   // nothing is drawn by default
    return handled ? 1 : ui_default_proc(w, msg, arg);
}

// ---- Drawing -----------------------------------------------------------------------------------

static int check_c(lua_State *L, int rc, const char *what)
{
    if (rc < 0)
        lui_fail(L, what);
    return 0;
}

static int geom(lua_State *L, int first, int n, int v[])
{
    for (int i = 0; i < n; i++)
        v[i] = (int)lui_arg_int(L, first + i, "coordinate");
    return first + n;
}

static bool opt_flag(lua_State *L, int idx)
{
    return !lua_isnoneornil(L, idx) && lua_toboolean(L, idx);
}

static int d_rect(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[4];
    int next = geom(L, 2, 4, v);
    int c = lui_color_arg(L, next);
    return check_c(L, ui_draw_rect(o->w, v[0], v[1], v[2], v[3], c, opt_flag(L, next + 1)), "draw_rect");
}

static int d_line(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[4];
    int next = geom(L, 2, 4, v);
    return check_c(L, ui_draw_line(o->w, v[0], v[1], v[2], v[3], lui_color_arg(L, next)), "draw_line");
}

static int d_circle(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[3];
    int next = geom(L, 2, 3, v);
    int c = lui_color_arg(L, next);
    return check_c(L, ui_draw_circle(o->w, v[0], v[1], v[2], c, opt_flag(L, next + 1)), "draw_circle");
}

static int d_text(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[2];
    int next = geom(L, 2, 2, v);
    const char *s = lui_arg_str(L, next, "text");
    int fg = lui_color_arg(L, next + 1);
    int bg = lua_isnoneornil(L, next + 2) ? -1 : lui_color_arg(L, next + 2);
    return check_c(L, ui_draw_text(o->w, v[0], v[1], s, fg, bg), "draw_text");
}

static int d_bevel(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[4];
    int next = geom(L, 2, 4, v);
    return check_c(L, ui_draw_bevel(o->w, v[0], v[1], v[2], v[3], opt_flag(L, next)), "draw_bevel");
}

static int d_focus(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[4];
    geom(L, 2, 4, v);
    return check_c(L, ui_draw_focus(o->w, v[0], v[1], v[2], v[3]), "draw_focus");
}

static int d_clip(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[4];
    geom(L, 2, 4, v);
    return check_c(L, ui_draw_clip(o->w, v[0], v[1], v[2], v[3]), "clip");
}

static int d_image(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[2];
    int next = geom(L, 2, 2, v);
    lua_getfield(L, next, "slot");
    int slot = (int)lui_arg_int(L, -1, "image");
    return check_c(L, ui_draw_image(o->w, v[0], v[1], slot), "draw_image");
}

static int d_text_width(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int n = ui_text_width(o->w, lui_arg_str(L, 2, "text"));
    if (n < 0)
        lui_fail(L, "text_width");
    lua_pushinteger(L, n);
    return 1;
}

const lui_meth lui_draw_meths[] = {
    { "draw_rect", d_rect }, { "draw_line", d_line }, { "draw_circle", d_circle },
    { "draw_text", d_text }, { "draw_bevel", d_bevel }, { "draw_focus", d_focus },
    { "clip", d_clip }, { "draw_image", d_image }, { "text_width", d_text_width },
    { NULL, NULL },
};

// ---- The kind --------------------------------------------------------------------------------------

static ui_widget *create_custom(lua_State *L, ui_widget *parent, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_widget_new(parent, custom_proc, x, y, w, h, 0);
}

static int get_font_height(lua_State *L, lui_obj *o)
{
    lua_pushinteger(L, ui_font_height(o->w));
    return 1;
}

static int m_capture(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (ui_widget_capture(o->w) < 0)
        lui_fail(L, "capture");
    return 0;
}

static const lui_prop custom_props[] = { { "font_height", get_font_height, NULL }, { NULL, NULL, NULL } };
static const lui_meth custom_meths[] = { { "capture", m_capture }, { NULL, NULL } };

#define MSG(name, msg) { name, LUI_MSG_BASE + (msg) }
static const lui_hook custom_hooks[] = {
    MSG("onpaint", UI_MSG_PAINT), MSG("onmousedown", UI_MSG_MOUSE_DOWN),
    MSG("onmouseup", UI_MSG_MOUSE_UP), MSG("onmousemove", UI_MSG_MOUSE_MOVE),
    MSG("onwheel", UI_MSG_WHEEL), MSG("onkeydown", UI_MSG_KEY_DOWN),
    MSG("onkeyup", UI_MSG_KEY_UP), MSG("onchar", UI_MSG_CHAR), MSG("onenter", UI_MSG_ENTER),
    MSG("onleave", UI_MSG_LEAVE), MSG("onfocusin", UI_MSG_FOCUS_IN),
    MSG("onfocusout", UI_MSG_FOCUS_OUT), MSG("ontheme", UI_MSG_THEME),
    MSG("onresize", UI_MSG_RESIZE), MSG("onenable", UI_MSG_ENABLE),
    { NULL, 0 },
};

const lui_kind lui_kind_custom = {
    .name = "widget", .base = &lui_kind_container, .props = custom_props, .meths = custom_meths,
    .hooks = custom_hooks, .create = create_custom,
};
