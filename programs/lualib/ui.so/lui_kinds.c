// The widget kinds: for each, its properties, methods, handler names and how to
// create it (data tables; the common part is in lui_object.c).
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "lui.h"

// ---- Helpers --------------------------------------------------------------------

static int get_ckey_bool(lua_State *L, const char *key, bool def)
{
    lui_shadow_get(L, key);
    lua_pushboolean(L, lua_isnil(L, -1) ? def : lua_toboolean(L, -1));
    lua_remove(L, -2);
    return 1;
}

static bool opt_bool_field(lua_State *L, int t, const char *name, bool def)
{
    lua_getfield(L, t, name);
    bool v = def;
    if (!lua_isnil(L, -1)) {
        if (lua_type(L, -1) != LUA_TBOOLEAN)
            luaL_error(L, "ui: %s: boolean expected, got %s", name, luaL_typename(L, -1));
        v = lua_toboolean(L, -1);
    }
    lua_pop(L, 1);
    return v;
}

// ---- Window ------------------------------------------------------------------------

static ui_widget *create_window(lua_State *L, ui_widget *parent, int x, int y, int w, int h, int t)
{
    (void)parent;
    (void)x;
    (void)y;
    lua_getfield(L, t, "title");
    const char *title = lua_isnil(L, -1) ? "" : lui_arg_str(L, -1, "title");
    unsigned flags = opt_bool_field(L, t, "resizable", false) ? UI_RESIZABLE : 0;
    lui_ensure_init(L, "ui.window");
    ui_widget *win = ui_window_new(title, w, h, flags);
    lua_pop(L, 1);
    return win;
}

static int get_title(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "title");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushstring(L, "");
    }
    return 1;
}

static void set_title(lua_State *L, lui_obj *o, int v)
{
    const char *s = lui_arg_str(L, v, "title");
    if (ui_window_set_title(o->w, s) < 0)
        lui_fail(L, "title");
    lua_pushvalue(L, v);
    lui_shadow_set(L, "title");
}

static int get_resizable(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "resizable", false);
}

static int get_menu(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "menutbl");
    return 1;
}

static void set_menu(lua_State *L, lui_obj *o, int v)
{
    if (lua_isnil(L, v)) {
        if (ui_window_set_menu(o->w, NULL, 0) < 0)
            lui_fail(L, "menu");
        lua_pushnil(L);
        lui_shadow_set(L, "menutbl");
        lua_pushnil(L);
        lui_shadow_set(L, "menu");
        return;
    }
    wm_menu_item *items;
    size_t n = lui_menu_build(L, v, true, 1, &items);
    // stack: ..., items userdata, map
    if (n == 0)
        luaL_error(L, "ui: menu: no entries");
    if (ui_window_set_menu(o->w, items, n) < 0)
        lui_fail(L, "menu");
    ui_on(o->w, UI_MENU, lui_cb, NULL);   // picks reach Lua even before onmenu is set
    lua_pushvalue(L, -1);
    lui_shadow_set(L, "menu");           // the id map
    lua_pushvalue(L, v);
    lui_shadow_set(L, "menutbl");
    lua_pop(L, 2);
}

static int get_default(lua_State *L, lui_obj *o)
{
    ui_widget *w = ui_window_default(o->w);
    if (w == NULL)
        lua_pushnil(L);
    else
        lui_push(L, w);
    return 1;
}

static void set_default(lua_State *L, lui_obj *o, int v)
{
    lui_obj *d = lui_opt(L, v);
    if (ui_window_set_default(o->w, d != NULL ? d->w : NULL) < 0)
        lui_fail(L, "default");
}

static int get_cancel(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "cancel");
    return 1;
}

static void set_cancel(lua_State *L, lui_obj *o, int v)
{
    lui_obj *d = lui_opt(L, v);
    if (ui_window_set_cancel(o->w, d != NULL ? d->w : NULL) < 0)
        lui_fail(L, "cancel");
    lua_pushvalue(L, v);
    lui_shadow_set(L, "cancel");
}

static int get_focused_widget(lua_State *L, lui_obj *o)
{
    ui_widget *w = ui_window_focused(o->w);
    if (w == NULL)
        lua_pushnil(L);
    else
        lui_push(L, w);
    return 1;
}

static int get_id(lua_State *L, lui_obj *o)
{
    lua_pushinteger(L, ui_window_id(o->w));
    return 1;
}

static const lui_prop window_props[] = {
    { "title", get_title, set_title }, { "resizable", get_resizable, NULL },
    { "menu", get_menu, set_menu }, { "default", get_default, set_default },
    { "cancel", get_cancel, set_cancel }, { "focused_widget", get_focused_widget, NULL },
    { "id", get_id, NULL },
    { NULL, NULL, NULL },
};

static const lui_hook window_hooks[] = {
    { "onclose", UI_CLOSE }, { "onresize", UI_RESIZED }, { "onfocus", UI_FOCUS },
    { "onlost", UI_LOST },
    { NULL, 0 },
};

// ---- Label, button, check, radio, group -----------------------------------------------

static ui_widget *create_label(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_label_new(p, x, y, w, h, "");
}

static ui_widget *create_button(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_button_new(p, x, y, w, h, "");
}

static ui_widget *create_check(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_check_new(p, x, y, w, h, "");
}

static ui_widget *create_radio(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_radio_new(p, x, y, w, h, "");
}

static ui_widget *create_group(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_group_new(p, x, y, w, h, NULL);
}

static const char *const align_names[] = { "left", "center", "right", NULL };

static int get_align(lua_State *L, lui_obj *o)
{
    (void)o;
    lua_pushstring(L, align_names[lui_shadow_int(L, "align", 0)]);
    return 1;
}

static void set_align(lua_State *L, lui_obj *o, int v)
{
    int a = lui_arg_enum(L, v, "align", align_names);
    if (ui_label_set_align(o->w, a) < 0)
        lui_fail(L, "align");
    lui_shadow_set_int(L, "align", a);
}

static const lui_prop label_props[] = { { "align", get_align, set_align }, { NULL, NULL, NULL } };

static int get_checked(lua_State *L, lui_obj *o)
{
    lua_pushboolean(L, ui_check_get(o->w));
    return 1;
}

static void set_checked(lua_State *L, lui_obj *o, int v)
{
    if (ui_check_set(o->w, lui_arg_bool(L, v, "checked")) < 0)
        lui_fail(L, "checked");
}

static const lui_prop check_props[] = { { "checked", get_checked, set_checked }, { NULL, NULL, NULL } };

static int get_selected_radio_flag(lua_State *L, lui_obj *o)
{
    lua_pushboolean(L, ui_radio_get(o->w));
    return 1;
}

static void set_selected_radio_flag(lua_State *L, lui_obj *o, int v)
{
    if (!lui_arg_bool(L, v, "selected"))
        luaL_error(L, "ui: selected: select another radio instead of clearing this one");
    if (ui_radio_set(o->w) < 0)
        lui_fail(L, "selected");
}

static const lui_prop radio_props[] = {
    { "selected", get_selected_radio_flag, set_selected_radio_flag }, { NULL, NULL, NULL },
};

static const lui_hook click_hooks[] = { { "onclick", UI_CLICKED }, { NULL, 0 } };
static const lui_hook change_hooks[] = { { "onchange", UI_CHANGED }, { NULL, 0 } };
static const lui_hook text_hooks[] = {
    { "onchange", UI_CHANGED }, { "onactivate", UI_ACTIVATE }, { NULL, 0 },
};

static const lui_kind kind_label = { .name = "label", .base = &lui_kind_common,
                                     .props = label_props, .create = create_label };
static const lui_kind kind_button = { .name = "button", .base = &lui_kind_common,
                                      .hooks = click_hooks, .create = create_button };
static const lui_kind kind_check = { .name = "check", .base = &lui_kind_common,
                                     .props = check_props, .hooks = change_hooks,
                                     .create = create_check };
static const lui_kind kind_radio = { .name = "radio", .base = &lui_kind_common,
                                     .props = radio_props, .hooks = change_hooks,
                                     .create = create_radio };
static const lui_kind kind_group = { .name = "group", .base = &lui_kind_container,
                                     .create = create_group };

// ---- Selections (field and area) -------------------------------------------------------
// C: bytes [start, end), 0-based. Lua: (i, j) like string.sub, 1-based, inclusive;
// an empty selection at i is (i, i - 1).

static void parse_selection(lua_State *L, size_t *start, size_t *end)
{
    lua_Integer i = lui_arg_int(L, 2, "i");
    lua_Integer j = lui_arg_int(L, 3, "j");
    if (i < 1 || j < i - 1)
        luaL_error(L, "ui: select: bad range (%d, %d)", (int)i, (int)j);
    *start = (size_t)(i - 1);
    *end = (size_t)j;
}

static int push_selection(lua_State *L, size_t s, size_t e)
{
    lua_pushinteger(L, (lua_Integer)s + 1);
    lua_pushinteger(L, (lua_Integer)e);
    return 2;
}

static int field_select(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    size_t s, e;
    parse_selection(L, &s, &e);
    if (ui_field_select(o->w, s, e) < 0)
        lui_fail(L, "select");
    return 0;
}

static int field_selection(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    size_t s, e;
    if (ui_field_selection(o->w, &s, &e) < 0)
        lui_fail(L, "selection");
    return push_selection(L, s, e);
}

static int area_select(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    size_t s, e;
    parse_selection(L, &s, &e);
    if (ui_area_select(o->w, s, e) < 0)
        lui_fail(L, "select");
    return 0;
}

static int area_selection(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    size_t s, e;
    if (ui_area_selection(o->w, &s, &e) < 0)
        lui_fail(L, "selection");
    return push_selection(L, s, e);
}

static int area_append(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (ui_area_append(o->w, lui_arg_str(L, 2, "append")) < 0)
        lui_fail(L, "append");
    return 0;
}

// ---- Text field -------------------------------------------------------------------------------

static ui_widget *create_field(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_field_new(p, x, y, w, h);
}

static int get_password(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "password", false);
}

static void set_password(lua_State *L, lui_obj *o, int v)
{
    bool on = lui_arg_bool(L, v, "password");
    if (ui_field_set_password(o->w, on) < 0)
        lui_fail(L, "password");
    lua_pushboolean(L, on);
    lui_shadow_set(L, "password");
}

static int get_field_max(lua_State *L, lui_obj *o)
{
    (void)o;
    lua_pushinteger(L, lui_shadow_int(L, "max_length", 255));
    return 1;
}

static void set_field_max(lua_State *L, lui_obj *o, int v)
{
    lua_Integer n = lui_arg_int(L, v, "max_length");
    if (n < 0 || ui_field_set_max_length(o->w, (size_t)n) < 0)
        luaL_error(L, "ui: max_length: %d is not valid", (int)n);
    lui_shadow_set_int(L, "max_length", n);
}

static const lui_prop field_props[] = {
    { "max_length", get_field_max, set_field_max }, { "password", get_password, set_password },
    { NULL, NULL, NULL },
};
static const lui_meth field_meths[] = {
    { "select", field_select }, { "selection", field_selection }, { NULL, NULL },
};
static const lui_kind kind_field = { .name = "field", .base = &lui_kind_common,
                                     .props = field_props, .meths = field_meths,
                                     .hooks = text_hooks, .create = create_field };

// ---- Text area -----------------------------------------------------------------------------------

static ui_widget *create_area(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    return ui_area_new(p, x, y, w, h, opt_bool_field(L, t, "nowrap", false) ? UI_AREA_NOWRAP : 0);
}

static int get_nowrap(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "nowrap", false);
}

static int get_readonly(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "readonly", false);
}

static void set_readonly(lua_State *L, lui_obj *o, int v)
{
    bool on = lui_arg_bool(L, v, "readonly");
    if (ui_area_set_readonly(o->w, on) < 0)
        lui_fail(L, "readonly");
    lua_pushboolean(L, on);
    lui_shadow_set(L, "readonly");
}

static int get_area_max(lua_State *L, lui_obj *o)
{
    (void)o;
    lua_pushinteger(L, lui_shadow_int(L, "max_length", 16384));
    return 1;
}

static void set_area_max(lua_State *L, lui_obj *o, int v)
{
    lua_Integer n = lui_arg_int(L, v, "max_length");
    if (n < 0 || ui_area_set_max_length(o->w, (size_t)n) < 0)
        luaL_error(L, "ui: max_length: %d is not valid", (int)n);
    lui_shadow_set_int(L, "max_length", n);
}

static const lui_prop area_props[] = {
    { "nowrap", get_nowrap, NULL }, { "max_length", get_area_max, set_area_max },
    { "readonly", get_readonly, set_readonly }, { NULL, NULL, NULL },
};
static const lui_meth area_meths[] = {
    { "append", area_append }, { "select", area_select }, { "selection", area_selection },
    { NULL, NULL },
};
static const lui_kind kind_area = { .name = "area", .base = &lui_kind_common,
                                    .props = area_props, .meths = area_meths,
                                    .hooks = text_hooks, .ckeys = "nowrap", .create = create_area };

// ---- Scroll bar -------------------------------------------------------------------------------------

static ui_widget *create_scroll(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    return ui_scroll_new(p, x, y, w, h, opt_bool_field(L, t, "vertical", true));
}

static int get_vertical(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "vertical", true);
}

// Set one of min, max, page: the library takes all four together.
static void scroll_set(lua_State *L, lui_obj *o, const char *key, lua_Integer v)
{
    lua_Integer mn = lui_shadow_int(L, "min", 0), mx = lui_shadow_int(L, "max", 100);
    lua_Integer pg = lui_shadow_int(L, "page", 10);
    if (strcmp(key, "min") == 0)
        mn = v;
    else if (strcmp(key, "max") == 0)
        mx = v;
    else
        pg = v;
    if (mx < mn || pg < 0)
        luaL_error(L, "ui: %s: needs min <= max and page >= 0", key);
    if (ui_scroll_set(o->w, (int)mn, (int)mx, (int)pg, ui_scroll_value(o->w)) < 0)
        lui_fail(L, key);
    lui_shadow_set_int(L, key, v);
}

#define SCROLL_PROP(name, def) \
    static int get_scroll_##name(lua_State *L, lui_obj *o) \
    { \
        (void)o; \
        lua_pushinteger(L, lui_shadow_int(L, #name, def)); \
        return 1; \
    } \
    static void set_scroll_##name(lua_State *L, lui_obj *o, int v) \
    { \
        scroll_set(L, o, #name, lui_arg_int(L, v, #name)); \
    }
SCROLL_PROP(min, 0)
SCROLL_PROP(max, 100)
SCROLL_PROP(page, 10)

static int get_scroll_value(lua_State *L, lui_obj *o)
{
    lua_pushinteger(L, ui_scroll_value(o->w));
    return 1;
}

static void set_scroll_value(lua_State *L, lui_obj *o, int v)
{
    if (ui_scroll_set_value(o->w, (int)lui_arg_int(L, v, "value")) < 0)
        lui_fail(L, "value");
}

static int get_scroll_step(lua_State *L, lui_obj *o)
{
    (void)o;
    lua_pushinteger(L, lui_shadow_int(L, "step", 1));
    return 1;
}

static void set_scroll_step(lua_State *L, lui_obj *o, int v)
{
    lua_Integer n = lui_arg_int(L, v, "step");
    if (n < 1 || ui_scroll_set_step(o->w, (int)n) < 0)
        luaL_error(L, "ui: step: must be at least 1");
    lui_shadow_set_int(L, "step", n);
}

static const lui_prop scroll_props[] = {
    { "vertical", get_vertical, NULL },
    { "min", get_scroll_min, set_scroll_min }, { "max", get_scroll_max, set_scroll_max },
    { "page", get_scroll_page, set_scroll_page },
    { "step", get_scroll_step, set_scroll_step },
    { "value", get_scroll_value, set_scroll_value },   // after the range: it is clamped to it
    { NULL, NULL, NULL },
};
static const lui_kind kind_scroll = { .name = "scroll", .base = &lui_kind_common,
                                      .props = scroll_props, .hooks = change_hooks,
                                      .ckeys = "vertical", .create = create_scroll };

// ---- List box and drop-down: rows ------------------------------------------------------------------
// Rows are 1-based in Lua. A row's value is any Lua value, kept in the user value
// table's "_values" array (nil is stored as a marker) and shifted with the rows.

static const char nil_marker;

static void values_push(lua_State *L)   // pushes the widget's (1) values array
{
    lui_push_uv(L, 1);
    lua_getfield(L, -1, "_values");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, "_values");
    }
    lua_remove(L, -2);
}

static void value_store(lua_State *L, int t, int row, int vidx)   // t[row] = value at vidx
{
    if (lua_isnoneornil(L, vidx))
        lua_pushlightuserdata(L, (void *)&nil_marker);
    else
        lua_pushvalue(L, vidx);
    lua_rawseti(L, t, row);
}

static int row_count(lui_obj *o)
{
    return ui_list_count(o->w);
}

// A 1-based row argument -> the 0-based index; raises when out of range.
static int check_row(lua_State *L, lui_obj *o, int idx, bool allow_end)
{
    lua_Integer r = lui_arg_int(L, idx, "row");
    int n = row_count(o);
    if (r < 1 || r > n + (allow_end ? 1 : 0))
        luaL_error(L, "ui: row %d is out of range (%d rows)", (int)r, n);
    return (int)r - 1;
}

static int m_add(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    const char *s = lui_arg_str(L, 2, "text");
    int row = ui_list_add(o->w, s, 0);
    if (row < 0)
        lui_fail(L, "add");
    values_push(L);
    value_store(L, lua_gettop(L), row + 1, 3);
    lua_pushinteger(L, row + 1);
    return 1;
}

static int m_insert(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int row = check_row(L, o, 2, true);
    const char *s = lui_arg_str(L, 3, "text");
    int n = row_count(o);
    if (ui_list_insert(o->w, row, s, 0) < 0)
        lui_fail(L, "insert");
    values_push(L);
    int t = lua_gettop(L);
    for (int i = n; i > row; i--) {   // rows row.. move down by one
        lua_rawgeti(L, t, i);
        lua_rawseti(L, t, i + 1);
    }
    value_store(L, t, row + 1, 4);
    lua_pushinteger(L, row + 1);
    return 1;
}

static int m_remove(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int row = check_row(L, o, 2, false);
    int n = row_count(o);
    if (ui_list_remove(o->w, row) < 0)
        lui_fail(L, "remove");
    values_push(L);
    int t = lua_gettop(L);
    for (int i = row + 1; i < n; i++) {
        lua_rawgeti(L, t, i + 1);
        lua_rawseti(L, t, i);
    }
    lua_pushnil(L);
    lua_rawseti(L, t, n);
    return 0;
}

static int m_clear(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (ui_list_clear(o->w) < 0)
        lui_fail(L, "clear");
    lua_pushnil(L);
    lui_shadow_set(L, "values");
    return 0;
}

static int m_row_text(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    lua_pushstring(L, ui_list_text(o->w, check_row(L, o, 2, false)));
    return 1;
}

static int m_row_value(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int row = check_row(L, o, 2, false);
    values_push(L);
    lua_rawgeti(L, -1, row + 1);
    if (lua_touserdata(L, -1) == &nil_marker)
        lua_pushnil(L);
    return 1;
}

static int m_set_text(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int row = check_row(L, o, 2, false);
    if (ui_list_set_text(o->w, row, lui_arg_str(L, 3, "text")) < 0)
        lui_fail(L, "set_text");
    return 0;
}

static int m_set_value(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int row = check_row(L, o, 2, false);
    values_push(L);
    value_store(L, lua_gettop(L), row + 1, 3);
    return 0;
}

static int m_is_selected(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    lua_pushboolean(L, ui_list_is_selected(o->w, check_row(L, o, 2, false)));
    return 1;
}

static int m_select(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int row = check_row(L, o, 2, false);
    bool on = lua_isnoneornil(L, 3) ? true : lui_arg_bool(L, 3, "on");
    if (ui_list_select(o->w, row, on) < 0)
        lui_fail(L, "select");
    return 0;
}

static int m_select_none(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (ui_list_select_none(o->w) < 0)
        lui_fail(L, "select_none");
    return 0;
}

static int m_show(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (ui_list_show(o->w, check_row(L, o, 2, false)) < 0)
        lui_fail(L, "show");
    return 0;
}

static int get_count(lua_State *L, lui_obj *o)
{
    lua_pushinteger(L, row_count(o));
    return 1;
}

static int get_current(lua_State *L, lui_obj *o)
{
    int c = ui_list_current(o->w);
    if (c < 0)
        lua_pushnil(L);
    else
        lua_pushinteger(L, c + 1);
    return 1;
}

static int get_selected(lua_State *L, lui_obj *o)
{
    int s = ui_list_selected(o->w);
    if (s < 0)
        lua_pushnil(L);
    else
        lua_pushinteger(L, s + 1);
    return 1;
}

static void set_selected(lua_State *L, lui_obj *o, int v)
{
    int rc;
    if (lua_isnil(L, v)) {
        rc = ui_list_select_none(o->w);
    } else {
        lua_Integer r = lui_arg_int(L, v, "selected");
        if (r < 1 || r > row_count(o))
            luaL_error(L, "ui: row %d is out of range (%d rows)", (int)r, row_count(o));
        rc = ui_list_select(o->w, (int)r - 1, true);
    }
    if (rc < 0)
        lui_fail(L, "selected");
}

static int get_items(lua_State *L, lui_obj *o)
{
    int n = row_count(o);
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_pushstring(L, ui_list_text(o->w, i));
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

// items = { 'a', 'b', {'c', value} }: replaces every row.
static void set_items(lua_State *L, lui_obj *o, int v)
{
    luaL_checktype(L, v, LUA_TTABLE);
    v = lua_absindex(L, v);
    if (ui_list_clear(o->w) < 0)
        lui_fail(L, "items");
    lua_newtable(L);
    int vals = lua_gettop(L);
    size_t n = lua_rawlen(L, v);
    for (size_t i = 1; i <= n; i++) {
        lua_rawgeti(L, v, (lua_Integer)i);
        int e = lua_gettop(L);
        const char *s;
        if (lua_type(L, e) == LUA_TTABLE) {
            lua_rawgeti(L, e, 1);
            s = lui_arg_str(L, -1, "items");
            lua_rawgeti(L, e, 2);
            value_store(L, vals, (int)i, -1);
        } else {
            s = lui_arg_str(L, e, "items");
            lua_pushnil(L);
            value_store(L, vals, (int)i, -1);
        }
        if (ui_list_add(o->w, s, 0) < 0)
            lui_fail(L, "items");
        lua_settop(L, vals);
    }
    lua_pushvalue(L, vals);
    lui_shadow_set(L, "values");
}

static const lui_prop rows_props[] = {
    { "count", get_count, NULL }, { "items", get_items, set_items },
    { "selected", get_selected, set_selected },   // after the items
    { "current", get_current, NULL },
    { NULL, NULL, NULL },
};
static const lui_meth rows_meths[] = {
    { "add", m_add }, { "insert", m_insert }, { "remove", m_remove }, { "clear", m_clear },
    { "text", m_row_text }, { "value", m_row_value }, { "set_text", m_set_text },
    { "set_value", m_set_value }, { "is_selected", m_is_selected }, { "select", m_select },
    { "select_none", m_select_none },
    { NULL, NULL },
};
static const lui_kind kind_rows = { .name = "rows", .base = &lui_kind_common,
                                    .props = rows_props, .meths = rows_meths,
                                    .hooks = text_hooks };

static ui_widget *create_list(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    return ui_list_new(p, x, y, w, h, opt_bool_field(L, t, "multi", false) ? UI_LIST_MULTI : 0);
}

static int get_multi(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "multi", false);
}

static const lui_prop list_props[] = { { "multi", get_multi, NULL }, { NULL, NULL, NULL } };
static const lui_meth list_meths[] = { { "show", m_show }, { NULL, NULL } };
static const lui_kind kind_list = { .name = "list", .base = &kind_rows, .props = list_props,
                                    .meths = list_meths, .ckeys = "multi", .create = create_list };

static ui_widget *create_dropdown(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_dropdown_new(p, x, y, w, h);
}

static int get_rows(lua_State *L, lui_obj *o)
{
    (void)o;
    lua_pushinteger(L, lui_shadow_int(L, "rows", 8));
    return 1;
}

static void set_rows(lua_State *L, lui_obj *o, int v)
{
    lua_Integer n = lui_arg_int(L, v, "rows");
    if (n < 1 || n > 32 || ui_dropdown_set_rows(o->w, (int)n) < 0)
        luaL_error(L, "ui: rows: %d is not 1-32", (int)n);
    lui_shadow_set_int(L, "rows", n);
}

static int get_open(lua_State *L, lui_obj *o)
{
    lua_pushboolean(L, ui_dropdown_is_open(o->w));
    return 1;
}

static void set_open(lua_State *L, lui_obj *o, int v)
{
    if (ui_dropdown_open(o->w, lui_arg_bool(L, v, "open")) < 0)
        lui_fail(L, "open");
}

static const lui_prop dropdown_props[] = {
    { "rows", get_rows, set_rows }, { "open", get_open, set_open }, { NULL, NULL, NULL },
};
static const lui_kind kind_dropdown = { .name = "dropdown", .base = &kind_rows,
                                        .props = dropdown_props, .create = create_dropdown };

// ---- Progress bar ---------------------------------------------------------------------------------------

static ui_widget *create_progress(lua_State *L, ui_widget *p, int x, int y, int w, int h, int t)
{
    (void)L;
    (void)t;
    return ui_progress_new(p, x, y, w, h);
}

static void progress_range(lua_State *L, lui_obj *o, const char *key, lua_Integer v)
{
    lua_Integer mn = lui_shadow_int(L, "min", 0), mx = lui_shadow_int(L, "max", 100);
    if (key[1] == 'i')
        mn = v;
    else
        mx = v;
    if (mn >= mx)
        luaL_error(L, "ui: %s: needs min < max", key);
    if (ui_progress_set_range(o->w, (int)mn, (int)mx) < 0)
        lui_fail(L, key);
    lui_shadow_set_int(L, key, v);
}

#define PROGRESS_PROP(name, def) \
    static int get_progress_##name(lua_State *L, lui_obj *o) \
    { \
        (void)o; \
        lua_pushinteger(L, lui_shadow_int(L, #name, def)); \
        return 1; \
    } \
    static void set_progress_##name(lua_State *L, lui_obj *o, int v) \
    { \
        progress_range(L, o, #name, lui_arg_int(L, v, #name)); \
    }
PROGRESS_PROP(min, 0)
PROGRESS_PROP(max, 100)

static int get_progress_value(lua_State *L, lui_obj *o)
{
    lua_pushinteger(L, ui_progress_value(o->w));
    return 1;
}

static void set_progress_value(lua_State *L, lui_obj *o, int v)
{
    if (ui_progress_set(o->w, (int)lui_arg_int(L, v, "value")) < 0)
        lui_fail(L, "value");
}

static int get_show_text(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "show_text", false);
}

static void set_show_text(lua_State *L, lui_obj *o, int v)
{
    bool on = lui_arg_bool(L, v, "show_text");
    if (ui_progress_set_text(o->w, on) < 0)
        lui_fail(L, "show_text");
    lua_pushboolean(L, on);
    lui_shadow_set(L, "show_text");
}

static int get_busy(lua_State *L, lui_obj *o)
{
    (void)o;
    return get_ckey_bool(L, "busy", false);
}

static void set_busy(lua_State *L, lui_obj *o, int v)
{
    bool on = lui_arg_bool(L, v, "busy");
    if (ui_progress_set_busy(o->w, on) < 0)
        lui_fail(L, "busy");
    lua_pushboolean(L, on);
    lui_shadow_set(L, "busy");
}

static const lui_prop progress_props[] = {
    { "min", get_progress_min, set_progress_min }, { "max", get_progress_max, set_progress_max },
    { "value", get_progress_value, set_progress_value },
    { "show_text", get_show_text, set_show_text }, { "busy", get_busy, set_busy },
    { NULL, NULL, NULL },
};
static const lui_kind kind_progress = { .name = "progress", .base = &lui_kind_common,
                                        .props = progress_props, .create = create_progress };

// ---- Constructors as methods of containers ------------------------------------------

#define CONSTRUCTOR(fn, kind) \
    static int fn(lua_State *L) \
    { \
        lui_obj *o = lui_check(L, 1); \
        luaL_checktype(L, 2, LUA_TTABLE); \
        lui_construct(L, &kind, o->w, 2); \
        return 1; \
    }

CONSTRUCTOR(c_label, kind_label)
CONSTRUCTOR(c_button, kind_button)
CONSTRUCTOR(c_check, kind_check)
CONSTRUCTOR(c_radio, kind_radio)
CONSTRUCTOR(c_field, kind_field)
CONSTRUCTOR(c_area, kind_area)
CONSTRUCTOR(c_scroll, kind_scroll)
CONSTRUCTOR(c_list, kind_list)
CONSTRUCTOR(c_dropdown, kind_dropdown)
CONSTRUCTOR(c_group, kind_group)
CONSTRUCTOR(c_progress, kind_progress)
CONSTRUCTOR(c_widget, lui_kind_custom)
CONSTRUCTOR(c_image, lui_kind_image)

static const lui_meth container_meths[] = {
    { "label", c_label }, { "button", c_button }, { "check", c_check }, { "radio", c_radio },
    { "field", c_field }, { "area", c_area }, { "scroll", c_scroll }, { "list", c_list },
    { "dropdown", c_dropdown }, { "group", c_group }, { "progress", c_progress },
    { "widget", c_widget }, { "image", c_image },
    { NULL, NULL },
};

const lui_kind lui_kind_container = { .name = "container", .base = &lui_kind_common,
                                      .meths = container_meths };

const lui_kind lui_kind_window = {
    .name = "window", .base = &lui_kind_container, .props = window_props, .hooks = window_hooks,
    .ckeys = "title resizable", .create = create_window, .top = true,
};

