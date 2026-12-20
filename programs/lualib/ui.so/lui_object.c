// Widget userdata: the registry of live widgets, properties and methods looked
// up through the kind tables, constructors from tables, handlers and the C
// callbacks that reach them.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "lui.h"
#include "ui_font.h"

static const char widgets_key;   // registry: lightuserdata(ui_widget *) -> userdata

// ---- Argument checks --------------------------------------------------------

static void bad_arg(lua_State *L, int idx, const char *what, const char *expected)
{
    luaL_error(L, "ui: %s: %s expected, got %s", what, expected, luaL_typename(L, idx));
}

lua_Integer lui_arg_int(lua_State *L, int idx, const char *what)
{
    int ok;
    lua_Integer v = lua_tointegerx(L, idx, &ok);
    if (!ok)
        bad_arg(L, idx, what, "integer");
    return v;
}

bool lui_arg_bool(lua_State *L, int idx, const char *what)
{
    if (lua_type(L, idx) != LUA_TBOOLEAN)
        bad_arg(L, idx, what, "boolean");
    return lua_toboolean(L, idx);
}

const char *lui_arg_str(lua_State *L, int idx, const char *what)
{
    if (lua_type(L, idx) != LUA_TSTRING)
        bad_arg(L, idx, what, "string");
    return lua_tostring(L, idx);
}

// One of names (NULL-ended) -> its index.
int lui_arg_enum(lua_State *L, int idx, const char *what, const char *const *names)
{
    const char *s = lui_arg_str(L, idx, what);
    for (int i = 0; names[i] != NULL; i++) {
        if (strcmp(names[i], s) == 0)
            return i;
    }
    luaL_error(L, "ui: %s: unknown value '%s'", what, s);
    return -1;
}

// ---- Objects --------------------------------------------------------------------

lui_obj *lui_check_widget(lua_State *L, int idx)
{
    return luaL_checkudata(L, idx, LUI_META);
}

lui_obj *lui_check(lua_State *L, int idx)
{
    lui_obj *o = lui_check_widget(L, idx);
    if (o->state != LUI_ALIVE)
        luaL_error(L, "ui: widget destroyed");
    return o;
}

lui_obj *lui_opt(lua_State *L, int idx)
{
    return lua_isnoneornil(L, idx) ? NULL : lui_check(L, idx);
}

void lui_push_uv(lua_State *L, int self)
{
    lua_getiuservalue(L, self, 1);
}

lua_Integer lui_shadow_int(lua_State *L, const char *key, lua_Integer def)
{
    lui_shadow_get(L, key);
    lua_Integer v = lua_isinteger(L, -1) ? lua_tointeger(L, -1) : def;
    lua_pop(L, 1);
    return v;
}

void lui_shadow_set_int(lua_State *L, const char *key, lua_Integer v)
{
    lua_pushinteger(L, v);
    lui_shadow_set(L, key);
}

void lui_shadow_get(lua_State *L, const char *key)
{
    lui_push_uv(L, 1);
    char name[32];
    snprintf(name, sizeof name, "_%s", key);
    lua_getfield(L, -1, name);
    lua_remove(L, -2);
}

void lui_shadow_set(lua_State *L, const char *key)
{
    lui_push_uv(L, 1);
    lua_insert(L, -2);
    char name[32];
    snprintf(name, sizeof name, "_%s", key);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

// The widget's destruction: the Lua object dies, whatever Lua still holds.
static void destroyed_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    lua_State *L = lui_cur;
    int top = lua_gettop(L);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &widgets_key);
    lua_rawgetp(L, -1, w);
    if (lua_isnil(L, -1)) {
        lua_settop(L, top);
        return;
    }
    int self = lua_gettop(L);
    lui_obj *o = lua_touserdata(L, self);
    o->w = NULL;
    o->state = LUI_DYING;   // ondestroy sees a dead widget whose data is still there
    lua_getiuservalue(L, self, 1);
    lua_getfield(L, -1, "_image");
    if (!lua_isnil(L, -1))
        lui_image_unshow(L, lua_gettop(L));
    lua_pop(L, 1);
    lua_rawgeti(L, -1, UI_DESTROYED);
    if (!lua_isnil(L, -1)) {
        lua_pushvalue(L, self);
        lui_pcall_handler(L, 1);
    }
    o->state = LUI_DEAD;
    lua_newtable(L);
    lua_setiuservalue(L, self, 1);
    lua_pushnil(L);
    lua_rawsetp(L, top + 1, w);
    lua_settop(L, top);
}

void lui_wrap(lua_State *L, ui_widget *w, const lui_kind *k)
{
    lui_obj *o = lua_newuserdatauv(L, sizeof *o, 1);
    o->w = w;
    o->kind = k;
    o->state = LUI_ALIVE;
    luaL_setmetatable(L, LUI_META);
    lua_newtable(L);
    lua_setiuservalue(L, -2, 1);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &widgets_key);
    lua_pushvalue(L, -2);
    lua_rawsetp(L, -2, w);
    lua_pop(L, 1);
    ui_on(w, UI_DESTROYED, destroyed_cb, NULL);
    if (k->top)
        ui_on(w, UI_LOST, lui_cb, NULL);
}

void lui_push(lua_State *L, ui_widget *w)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &widgets_key);
    lua_rawgetp(L, -1, w);
    lua_remove(L, -2);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lui_wrap(L, w, &lui_kind_widget);
    }
}

void lui_reset_objects(lua_State *L)
{
    // ui_exit destroyed everything and the callbacks emptied the table; start clean anyway.
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &widgets_key);
}

// ---- Handlers and the C callback -----------------------------------------------

void lui_set_handler(lua_State *L, int self, int event, int vidx)
{
    lui_obj *o = lui_check(L, self);
    vidx = lua_absindex(L, vidx);
    self = lua_absindex(L, self);
    if (!lua_isnil(L, vidx) && !lua_isfunction(L, vidx))
        luaL_error(L, "ui: a handler is a function or nil, not a %s", luaL_typename(L, vidx));
    lua_getiuservalue(L, self, 1);
    lua_pushvalue(L, vidx);
    lua_rawseti(L, -2, event);
    lua_pop(L, 1);
    if (event == UI_DESTROYED || event >= LUI_MSG_BASE)   // not library events
        return;
    // UI_LOST keeps the binding's callback: it uploads the images again.
    ui_on(o->w, event, lua_isnil(L, vidx) && event != UI_LOST ? NULL : lui_cb, NULL);
}

// The Lua id of the picked menu item: the window's bar ids are 1.., a popup's 1000..
static void push_menu_id(lua_State *L, int uv, int id)
{
    bool popup = id >= LUI_POPUP_ID_BASE;
    lua_getfield(L, uv, popup ? "_popup" : "_menu");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, popup ? id - LUI_POPUP_ID_BASE + 1 : id);
        if (!lua_isnil(L, -1)) {
            lua_remove(L, -2);
            return;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    lua_pushinteger(L, id);
}

static int push_args(lua_State *L, int event, void *arg, int uv)
{
    switch (event) {
    case UI_RESIZED:
        lua_pushinteger(L, ((ui_size *)arg)->w);
        lua_pushinteger(L, ((ui_size *)arg)->h);
        return 2;
    case UI_FOCUS:
        lua_pushboolean(L, *(bool *)arg);
        return 1;
    case UI_MENU:
        push_menu_id(L, uv, *(int *)arg);
        return 1;
    case UI_DIALOG_DONE:
        return lui_dialog_args(L, uv, *(int *)arg);
    case UI_CONTEXT: {
        ui_context *c = arg;
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, c->x);
        lua_setfield(L, -2, "x");
        lua_pushinteger(L, c->y);
        lua_setfield(L, -2, "y");
        lua_pushboolean(L, c->keyboard);
        lua_setfield(L, -2, "keyboard");
        return 1;
    }
    default:
        return 0;
    }
}

void lui_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    lua_State *L = lui_cur;
    int top = lua_gettop(L);
    lua_rawgetp(L, LUA_REGISTRYINDEX, &widgets_key);
    lua_rawgetp(L, -1, w);
    if (lua_isnil(L, -1)) {
        lua_settop(L, top);
        return;
    }
    int self = lua_gettop(L);
    lua_getiuservalue(L, self, 1);
    int uv = lua_gettop(L);
    if (event == UI_LOST)
        lui_images_lost(L);
    if (event == UI_DIALOG_DONE)
        lui_dialog_record(L, w, uv, *(int *)arg);
    lua_rawgeti(L, uv, event);
    if (!lua_isnil(L, -1)) {   // fn, then the arguments: the widget first
        lua_pushvalue(L, self);
        int n = push_args(L, event, arg, uv);
        lui_pcall_handler(L, 1 + n);
    }
    if (event == UI_MENU_CLOSED) {   // a popup's ids live until it closes
        lua_pushnil(L);
        lua_setfield(L, uv, "_popup");
    }
    lua_settop(L, top);
}

// ---- Kind lookups ----------------------------------------------------------------

static const lui_prop *find_prop(const lui_kind *k, const char *name)
{
    for (; k != NULL; k = k->base) {
        for (const lui_prop *p = k->props; p != NULL && p->name != NULL; p++) {
            if (strcmp(p->name, name) == 0)
                return p;
        }
    }
    return NULL;
}

static const lui_meth *find_meth(const lui_kind *k, const char *name)
{
    for (; k != NULL; k = k->base) {
        for (const lui_meth *m = k->meths; m != NULL && m->name != NULL; m++) {
            if (strcmp(m->name, name) == 0)
                return m;
        }
    }
    return NULL;
}

static const lui_hook *find_hook(const lui_kind *k, const char *name)
{
    for (; k != NULL; k = k->base) {
        for (const lui_hook *h = k->hooks; h != NULL && h->name != NULL; h++) {
            if (strcmp(h->name, name) == 0)
                return h;
        }
    }
    return NULL;
}

static bool in_words(const char *words, const char *name)
{
    size_t n = strlen(name);
    for (const char *p = words; p != NULL && *p != '\0';) {
        const char *end = strchr(p, ' ');
        size_t len = end != NULL ? (size_t)(end - p) : strlen(p);
        if (len == n && strncmp(p, name, n) == 0)
            return true;
        if (end == NULL)
            break;
        p = end + 1;
    }
    return false;
}

static bool is_ckey(const lui_kind *k, const char *name)
{
    for (; k != NULL; k = k->base) {
        if (in_words(k->ckeys, name))
            return true;
    }
    return false;
}

// ---- __index and __newindex ---------------------------------------------------------

static int obj_index(lua_State *L)
{
    lui_obj *o = lui_check_widget(L, 1);
    if (lua_type(L, 2) != LUA_TSTRING)
        return luaL_error(L, "ui: property names are strings, not %s", luaL_typename(L, 2));
    const char *key = lua_tostring(L, 2);
    if (o->state != LUI_ALIVE) {
        if (strcmp(key, "alive") == 0) {
            lua_pushboolean(L, 0);
            return 1;
        }
        if (strcmp(key, "kind") == 0) {
            lua_pushstring(L, o->kind->name);
            return 1;
        }
        if (strcmp(key, "data") == 0 && o->state == LUI_DYING) {
            lui_push_uv(L, 1);
            lua_getfield(L, -1, "data");
            return 1;
        }
        return luaL_error(L, "ui: widget destroyed");
    }
    // The most derived kind wins: a list's text(row) method hides the common text property.
    for (const lui_kind *k = o->kind; k != NULL; k = k->base) {
        for (const lui_prop *p = k->props; p != NULL && p->name != NULL; p++) {
            if (strcmp(p->name, key) == 0)
                return p->get(L, o);
        }
        for (const lui_meth *m = k->meths; m != NULL && m->name != NULL; m++) {
            if (strcmp(m->name, key) == 0) {
                lua_pushcfunction(L, m->fn);
                return 1;
            }
        }
        for (const lui_hook *h = k->hooks; h != NULL && h->name != NULL; h++) {
            if (strcmp(h->name, key) == 0) {
                lui_push_uv(L, 1);
                lua_rawgeti(L, -1, h->event);
                return 1;
            }
        }
    }
    for (const lui_meth *m = lui_draw_meths; m->name != NULL; m++) {
        if (strcmp(m->name, key) == 0) {
            lua_pushcfunction(L, m->fn);
            return 1;
        }
    }
    return luaL_error(L, "ui: no property '%s' in %s", key, o->kind->name);
}

static int obj_newindex(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (lua_type(L, 2) != LUA_TSTRING)
        return luaL_error(L, "ui: property names are strings, not %s", luaL_typename(L, 2));
    const char *key = lua_tostring(L, 2);
    const lui_meth *m = find_meth(o->kind, key);
    const lui_prop *p = find_prop(o->kind, key);
    if (m != NULL)
        return luaL_error(L, "ui: '%s' of %s is a method", key, o->kind->name);
    if (p != NULL) {
        if (p->set == NULL)
            return luaL_error(L, "ui: property '%s' of %s is read-only", key, o->kind->name);
        p->set(L, o, 3);
        return 0;
    }
    const lui_hook *h = find_hook(o->kind, key);
    if (h != NULL) {
        lui_set_handler(L, 1, h->event, 3);
        return 0;
    }
    return luaL_error(L, "ui: no property '%s' in %s", key, o->kind->name);
}

static int obj_tostring(lua_State *L)
{
    lui_obj *o = lui_check_widget(L, 1);
    lua_pushfstring(L, "ui.%s (%s)", o->kind->name, o->state == LUI_ALIVE ? "alive" : "destroyed");
    return 1;
}

// ---- Constructors ---------------------------------------------------------------------

static bool coord_key(const char *name)
{
    return name[1] == '\0' && strchr("xywh", name[0]) != NULL;
}

// Every key of the constructor's table must be known: catches typos.
static void check_keys(lua_State *L, const lui_kind *k, int t)
{
    lua_pushnil(L);
    while (lua_next(L, t) != 0) {
        lua_pop(L, 1);   // the key stays
        if (lua_type(L, -1) != LUA_TSTRING)
            luaL_error(L, "ui: %s: keys are strings, not %s", k->name, luaL_typename(L, -1));
        const char *name = lua_tostring(L, -1);
        bool ok;
        if (coord_key(name))   // a window is placed by the WM: no x, y
            ok = !(k->top && (name[0] == 'x' || name[0] == 'y'));
        else
            ok = is_ckey(k, name) || find_prop(k, name) != NULL || find_hook(k, name) != NULL;
        if (!ok)
            luaL_error(L, "ui: no property '%s' in %s", name, k->name);
    }
}

static int opt_coord(lua_State *L, int t, const char *name, const char *kind)
{
    lua_getfield(L, t, name);
    int v = 0;
    if (!lua_isnil(L, -1)) {
        int ok;
        lua_Integer n = lua_tointegerx(L, -1, &ok);
        if (!ok || n < -32768 || n > 32767)
            luaL_error(L, "ui: %s: '%s' must be an integer", kind, name);
        v = (int)n;
    }
    lua_pop(L, 1);
    return v;
}

// Walk the chain base first, so the common properties come before the kind's.
static void apply_props(lua_State *L, const lui_kind *k, int t)
{
    if (k->base != NULL)
        apply_props(L, k->base, t);
    for (const lui_prop *p = k->props; p != NULL && p->name != NULL; p++) {
        if (coord_key(p->name) || in_words(k->ckeys, p->name))
            continue;   // read at creation
        lua_getfield(L, t, p->name);
        if (!lua_isnil(L, -1)) {
            if (p->set == NULL)
                luaL_error(L, "ui: property '%s' of %s is read-only", p->name, k->name);
            p->set(L, lua_touserdata(L, 1), lua_gettop(L));
        }
        lua_pop(L, 1);
    }
}

static void apply_hooks(lua_State *L, const lui_kind *k, int t)
{
    for (; k != NULL; k = k->base) {
        for (const lui_hook *h = k->hooks; h != NULL && h->name != NULL; h++) {
            lua_getfield(L, t, h->name);
            if (!lua_isnil(L, -1))
                lui_set_handler(L, 1, h->event, -1);
            lua_pop(L, 1);
        }
    }
}

// pcall'd: (self, table).
static int apply_table(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    apply_props(L, o->kind, 2);
    apply_hooks(L, o->kind, 2);
    return 0;
}

void lui_construct(lua_State *L, const lui_kind *k, ui_widget *parent, int t)
{
    t = lua_absindex(L, t);
    check_keys(L, k, t);
    int x = k->top ? 0 : opt_coord(L, t, "x", k->name);
    int y = k->top ? 0 : opt_coord(L, t, "y", k->name);
    int w = opt_coord(L, t, "w", k->name);
    int h = opt_coord(L, t, "h", k->name);
    if (k->top && (w <= 0 || h <= 0))
        luaL_error(L, "ui: %s: w and h are required", k->name);
    errno = 0;
    ui_widget *widget = k->create(L, parent, x, y, w, h, t);
    if (widget == NULL) {
        char what[40];
        snprintf(what, sizeof what, "ui.%s", k->name);
        lui_fail(L, what);
    }
    lui_wrap(L, widget, k);
    int self = lua_gettop(L);
    lua_getiuservalue(L, self, 1);
    for (const lui_kind *c = k; c != NULL; c = c->base) {   // creation-only keys stay readable
        for (const char *p = c->ckeys; p != NULL && *p != '\0';) {
            const char *end = strchr(p, ' ');
            size_t len = end != NULL ? (size_t)(end - p) : strlen(p);
            char name[40];
            snprintf(name, sizeof name, "%.*s", (int)len, p);
            lua_getfield(L, t, name);
            if (!lua_isnil(L, -1)) {
                char key[42];
                snprintf(key, sizeof key, "_%s", name);
                lua_setfield(L, -2, key);
            } else {
                lua_pop(L, 1);
            }
            p = end != NULL ? end + 1 : p + len;
        }
    }
    lua_pop(L, 1);
    lua_pushcfunction(L, apply_table);
    lua_pushvalue(L, self);
    lua_pushvalue(L, t);
    if (lua_pcall(L, 2, 0, 0) != LUA_OK) {   // a bad value: no half-built widget
        lui_obj *o = lua_touserdata(L, self);
        if (o->state == LUI_ALIVE)
            ui_widget_destroy(o->w);
        lua_error(L);
    }
}

// ---- The common properties and methods -------------------------------------------------

static void rect_of(lui_obj *o, int r[4])
{
    ui_widget_rect(o->w, &r[0], &r[1], &r[2], &r[3]);
}

static int get_rect_n(lua_State *L, lui_obj *o, int n)
{
    int r[4];
    rect_of(o, r);
    lua_pushinteger(L, r[n]);
    return 1;
}

static void set_rect_n(lua_State *L, lui_obj *o, int vidx, int n, const char *what)
{
    int r[4];
    rect_of(o, r);
    r[n] = (int)lui_arg_int(L, vidx, what);
    if (ui_widget_move(o->w, r[0], r[1], r[2], r[3]) < 0)
        lui_fail(L, what);
}

#define RECT_PROP(fn, n, name) \
    static int get_##fn(lua_State *L, lui_obj *o) { return get_rect_n(L, o, n); } \
    static void set_##fn(lua_State *L, lui_obj *o, int v) { set_rect_n(L, o, v, n, name); }
RECT_PROP(x, 0, "x")
RECT_PROP(y, 1, "y")
RECT_PROP(w, 2, "w")
RECT_PROP(h, 3, "h")

static int get_text(lua_State *L, lui_obj *o)
{
    lua_pushstring(L, ui_widget_text(o->w));
    return 1;
}

static void set_text(lua_State *L, lui_obj *o, int v)
{
    const char *s = lui_arg_str(L, v, "text");
    if (ui_widget_set_text(o->w, s) < 0)
        lui_fail(L, "text");
}

static int get_enabled(lua_State *L, lui_obj *o)
{
    lua_pushboolean(L, ui_widget_enabled(o->w));
    return 1;
}

static void set_enabled(lua_State *L, lui_obj *o, int v)
{
    if (ui_widget_enable(o->w, lui_arg_bool(L, v, "enabled")) < 0)
        lui_fail(L, "enabled");
}

static int get_visible(lua_State *L, lui_obj *o)
{
    lua_pushboolean(L, ui_widget_visible(o->w));
    return 1;
}

static void set_visible(lua_State *L, lui_obj *o, int v)
{
    if (ui_widget_show(o->w, lui_arg_bool(L, v, "visible")) < 0)
        lui_fail(L, "visible");
}

static int get_focused(lua_State *L, lui_obj *o)
{
    lua_pushboolean(L, ui_widget_has_focus(o->w));
    return 1;
}

static void set_focused(lua_State *L, lui_obj *o, int v)
{
    if (!lui_arg_bool(L, v, "focused"))
        luaL_error(L, "ui: focused: a widget loses the focus when another gets it");
    if (ui_widget_focus(o->w) < 0)
        lui_fail(L, "focused");
}

// The font property: a number (0-4, a built-in font) or the path of an .fvf file (ui_font.h).
static int get_font(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "font");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushinteger(L, 0);
    }
    return 1;
}

static void set_font(lua_State *L, lui_obj *o, int v)
{
    if (lua_type(L, v) == LUA_TSTRING) {
        const char *name = lua_tostring(L, v);
        int slot = ui_font_load(name);
        if (slot < 0)
            luaL_error(L, "ui: font: %s: %s", name, strerror(errno));
        if (ui_widget_set_font(o->w, slot) < 0)
            luaL_error(L, "ui: font: %s: %s", name, strerror(errno));
        lua_pushvalue(L, v);
        lui_shadow_set(L, "font");
        return;
    }
    lua_Integer f = lui_arg_int(L, v, "font");
    if (f < 0 || f > 4 || ui_widget_set_font(o->w, (int)f) < 0)
        luaL_error(L, "ui: font: %d is not a font (0-4, or the path of an .fvf file)", (int)f);
    lui_shadow_set_int(L, "font", f);
}

static int get_tab_index(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "tab_index");
    return 1;
}

static void set_tab_index(lua_State *L, lui_obj *o, int v)
{
    lua_Integer n = lui_arg_int(L, v, "tab_index");
    if (ui_widget_set_tab_index(o->w, (int)n) < 0)
        lui_fail(L, "tab_index");
    lui_shadow_set_int(L, "tab_index", n);
}

static int get_focusable(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_shadow_get(L, "focusable");   // nil until set: the kind's default is not readable
    return 1;
}

static void set_focusable(lua_State *L, lui_obj *o, int v)
{
    bool on = lui_arg_bool(L, v, "focusable");
    if (ui_widget_set_flags(o->w, on ? UI_FOCUSABLE : 0) < 0)
        lui_fail(L, "focusable");
    lua_pushboolean(L, on);
    lui_shadow_set(L, "focusable");
}

static int get_parent(lua_State *L, lui_obj *o)
{
    ui_widget *p = ui_widget_parent(o->w);
    if (p == NULL)
        lua_pushnil(L);
    else
        lui_push(L, p);
    return 1;
}

static int get_window(lua_State *L, lui_obj *o)
{
    ui_window *w = ui_widget_window(o->w);
    if (w == NULL)
        lua_pushnil(L);
    else
        lui_push(L, w);
    return 1;
}

static int get_kind(lua_State *L, lui_obj *o)
{
    lua_pushstring(L, o->kind->name);
    return 1;
}

static int get_alive(lua_State *L, lui_obj *o)
{
    (void)o;
    lua_pushboolean(L, 1);
    return 1;
}

static int get_data(lua_State *L, lui_obj *o)
{
    (void)o;
    lui_push_uv(L, 1);
    lua_getfield(L, -1, "data");
    return 1;
}

static void set_data(lua_State *L, lui_obj *o, int v)
{
    (void)o;
    lui_push_uv(L, 1);
    lua_pushvalue(L, v);
    lua_setfield(L, -2, "data");
    lua_pop(L, 1);
}

static int m_destroy(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    lua_State *saved = lui_cur;
    lui_cur = L;
    int r = ui_widget_destroy(o->w);
    lui_cur = saved;
    if (r < 0)
        lui_fail(L, "destroy");
    lui_raise_pending(L);
    return 0;
}

static int m_focus(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (ui_widget_focus(o->w) < 0)
        lui_fail(L, "focus");
    return 0;
}

static int m_move(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int v[4];
    static const char *const names[] = { "x", "y", "w", "h" };
    for (int i = 0; i < 4; i++)
        v[i] = (int)lui_arg_int(L, 2 + i, names[i]);
    if (ui_widget_move(o->w, v[0], v[1], v[2], v[3]) < 0)
        lui_fail(L, "move");
    return 0;
}

static int m_invalidate(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    if (lua_isnoneornil(L, 2)) {
        ui_widget_invalidate(o->w);
        return 0;
    }
    int v[4];
    static const char *const names[] = { "x", "y", "w", "h" };
    for (int i = 0; i < 4; i++)
        v[i] = (int)lui_arg_int(L, 2 + i, names[i]);
    ui_widget_invalidate_rect(o->w, v[0], v[1], v[2], v[3]);
    return 0;
}

static int m_edit(lua_State *L)
{
    static const char *const cmds[] = { "cut", "copy", "paste", "select_all", NULL };
    lui_obj *o = lui_check(L, 1);
    int c = lui_arg_enum(L, 2, "edit", cmds);
    int r = ui_widget_edit(o->w, (ui_edit_cmd)c);
    if (r < 0)
        lui_fail(L, "edit");
    lua_pushboolean(L, r == 1);
    return 1;
}

static int m_popup_menu(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int x = (int)lui_arg_int(L, 2, "x");
    int y = (int)lui_arg_int(L, 3, "y");
    wm_menu_item *items;
    size_t n = lui_menu_build(L, 4, false, LUI_POPUP_ID_BASE, &items);
    // stack: ..., items userdata, map
    lui_push_uv(L, 1);
    lua_pushvalue(L, -2);
    lua_setfield(L, -2, "_popup");
    lua_pop(L, 1);
    ui_on(o->w, UI_MENU, lui_cb, NULL);          // the picks and the close come to Lua
    ui_on(o->w, UI_MENU_CLOSED, lui_cb, NULL);
    if (ui_popup_menu(o->w, x, y, items, n) < 0)
        lui_fail(L, "popup_menu");
    return 0;
}

static int m_selected_radio(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    errno = 0;
    ui_widget *r = ui_radio_selected(o->w);
    if (r == NULL && errno != 0)
        lui_fail(L, "selected_radio");
    if (r == NULL)
        lua_pushnil(L);
    else
        lui_push(L, r);
    return 1;
}

static const lui_prop common_props[] = {
    { "x", get_x, set_x }, { "y", get_y, set_y }, { "w", get_w, set_w }, { "h", get_h, set_h },
    { "text", get_text, set_text },
    { "font", get_font, set_font },
    { "tab_index", get_tab_index, set_tab_index },
    { "focusable", get_focusable, set_focusable },
    { "enabled", get_enabled, set_enabled },
    { "visible", get_visible, set_visible },
    { "data", get_data, set_data },
    { "focused", get_focused, set_focused },
    { "parent", get_parent, NULL },
    { "window", get_window, NULL },
    { "kind", get_kind, NULL },
    { "alive", get_alive, NULL },
    { NULL, NULL, NULL },
};

static const lui_meth common_meths[] = {
    { "destroy", m_destroy }, { "focus", m_focus }, { "move", m_move },
    { "invalidate", m_invalidate }, { "edit", m_edit }, { "popup_menu", m_popup_menu },
    { "selected_radio", m_selected_radio },
    { NULL, NULL },
};

static const lui_hook common_hooks[] = {
    { "oncontext", UI_CONTEXT }, { "onmenu", UI_MENU }, { "onmenuclosed", UI_MENU_CLOSED },
    { "ondestroy", UI_DESTROYED },
    { NULL, 0 },
};

const lui_kind lui_kind_common = {
    .name = "widget", .props = common_props, .meths = common_meths, .hooks = common_hooks,
};

// Widgets the library made (a message box's buttons...): the common part only.
const lui_kind lui_kind_widget = { .name = "widget", .base = &lui_kind_common };

// ---- Module setup ---------------------------------------------------------------------------

void lui_open_objects(lua_State *L)
{
    if (luaL_newmetatable(L, LUI_META)) {
        lua_pushcfunction(L, obj_index);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, obj_newindex);
        lua_setfield(L, -2, "__newindex");
        lua_pushcfunction(L, obj_tostring);
        lua_setfield(L, -2, "__tostring");
    }
    lua_pop(L, 1);
    lui_reset_objects(L);
}
