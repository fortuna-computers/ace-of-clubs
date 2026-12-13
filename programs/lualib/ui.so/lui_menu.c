// Menus: Lua tables to wm_menu_item arrays, and the key strings of shortcuts.
//
//   win.menu = { {'File', {'Open...', id='open', key='Ctrl+O'}, '-',
//                         {'Quit', disabled=true}},
//                {'View', {'Grid', checked=true},
//                         {'Zoom', {'In', id='zin'}, {'Out', id='zout'}}} }
//
// A bar entry is a title followed by items; an item is a label string ('-': a
// separator) or a table {label, id=, key=, disabled=, checked=}; an item that
// holds item tables is a submenu. A popup menu is a list of items.
#include <ctype.h>
#include <string.h>

#include "lui.h"

static const struct { const char *name; int hid; } key_table[] = {
    { "f1", 0x3A }, { "f2", 0x3B }, { "f3", 0x3C }, { "f4", 0x3D }, { "f5", 0x3E }, { "f6", 0x3F },
    { "f7", 0x40 }, { "f8", 0x41 }, { "f9", 0x42 }, { "f10", 0x43 }, { "f11", 0x44 }, { "f12", 0x45 },
    { "enter", 0x28 }, { "esc", 0x29 }, { "backspace", 0x2A }, { "tab", 0x2B }, { "space", 0x2C },
    { "ins", 0x49 }, { "home", 0x4A }, { "pgup", 0x4B }, { "del", 0x4C }, { "end", 0x4D },
    { "pgdn", 0x4E }, { "right", 0x4F }, { "left", 0x50 }, { "down", 0x51 }, { "up", 0x52 },
    { "menu", 0x65 },
};

int lui_key_hid(const char *name)
{
    for (size_t i = 0; i < sizeof key_table / sizeof key_table[0]; i++) {
        if (strcasecmp(key_table[i].name, name) == 0)
            return key_table[i].hid;
    }
    return -1;
}

const char *lui_hid_name(int hid)
{
    for (size_t i = 0; i < sizeof key_table / sizeof key_table[0]; i++) {
        if (key_table[i].hid == hid)
            return key_table[i].name;
    }
    return NULL;
}

// "Ctrl+Shift+O" -> modifiers and a WM key (a character, lowercase, or a HID code).
static void parse_key(lua_State *L, const char *s, uint8_t *mods, uint32_t *key)
{
    static const struct { const char *name; uint8_t bit; } mod_names[] = {
        { "ctrl+", WM_MOD_CTRL }, { "shift+", WM_MOD_SHIFT }, { "alt+", WM_MOD_ALT },
        { "super+", WM_MOD_SUPER },
    };
    const char *p = s;
    bool again = true;
    *mods = 0;
    while (again) {
        again = false;
        for (size_t i = 0; i < sizeof mod_names / sizeof mod_names[0]; i++) {
            size_t n = strlen(mod_names[i].name);
            if (strncasecmp(p, mod_names[i].name, n) == 0 && p[n] != '\0') {
                *mods |= mod_names[i].bit;
                p += n;
                again = true;
            }
        }
    }
    int hid = lui_key_hid(p);
    if (hid >= 0) {
        *key = WM_KEY_HID((uint32_t)hid);
        return;
    }
    // One character (UTF-8 allowed).
    unsigned char c = (unsigned char)p[0];
    size_t len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 0;
    if (len == 0 || strlen(p) != len)
        luaL_error(L, "ui: bad shortcut key '%s'", s);
    uint32_t cp = len == 1 ? c : (c & (0xFFu >> (len + 1)));
    for (size_t i = 1; i < len; i++) {
        if (((unsigned char)p[i] & 0xC0) != 0x80)
            luaL_error(L, "ui: bad shortcut key '%s'", s);
        cp = (cp << 6) | ((unsigned char)p[i] & 0x3F);
    }
    *key = cp < 0x80 ? (uint32_t)tolower((int)cp) : cp;
}

typedef struct {
    wm_menu_item *items;
    size_t n;
    int map;          // stack index of the id map
    int id_base;
    int maxdepth;     // deepest depth an item may have
} build;

static bool opt_flag(lua_State *L, int item, const char *field)
{
    lua_getfield(L, item, field);
    bool on = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return on;
}

static bool has_subitems(lua_State *L, int item)
{
    size_t len = lua_rawlen(L, item);
    for (size_t i = 2; i <= len; i++) {
        lua_rawgeti(L, item, (lua_Integer)i);
        bool sub = lua_type(L, -1) == LUA_TTABLE;
        lua_pop(L, 1);
        if (sub)
            return true;
    }
    return false;
}

static wm_menu_item *next_slot(lua_State *L, build *b)
{
    if (b->n >= WM_MENU_ITEMS_MAX)
        luaL_error(L, "ui: a menu has at most %d items", WM_MENU_ITEMS_MAX);
    wm_menu_item *it = &b->items[b->n++];
    *it = (wm_menu_item){ 0 };
    return it;
}

static const char *check_label(lua_State *L, const char *label)
{
    if (strlen(label) > WM_MENU_LABEL_MAX)
        luaL_error(L, "ui: menu label '%s' is longer than %d bytes", label, WM_MENU_LABEL_MAX);
    return label;
}

// One item at the stack index idx (a string or a table), and its submenu.
static void add_item(lua_State *L, build *b, int idx, int depth)
{
    if (depth > b->maxdepth)
        luaL_error(L, "ui: menus nest at most %d levels", b->maxdepth + 1);
    if (lua_type(L, idx) == LUA_TSTRING) {
        const char *s = lua_tostring(L, idx);
        wm_menu_item *it = next_slot(L, b);
        it->depth = (uint8_t)depth;
        if (strcmp(s, "-") == 0) {
            it->flags = WM_MENU_SEPARATOR;
            it->label = "";
            return;
        }
        it->label = check_label(L, s);
        size_t k = lua_rawlen(L, b->map) + 1;
        lua_pushvalue(L, idx);   // a plain string item: its own id
        lua_rawseti(L, b->map, (lua_Integer)k);
        it->id = (uint16_t)(b->id_base + (int)k - 1);
        return;
    }
    if (lua_type(L, idx) != LUA_TTABLE)
        luaL_error(L, "ui: a menu item is a string or a table, not a %s", luaL_typename(L, idx));
    lua_rawgeti(L, idx, 1);
    if (lua_type(L, -1) != LUA_TSTRING)
        luaL_error(L, "ui: a menu item table starts with its label");
    const char *label = lua_tostring(L, -1);
    lua_pop(L, 1);   // the table anchors it
    wm_menu_item *it = next_slot(L, b);
    it->depth = (uint8_t)depth;
    it->label = check_label(L, label);
    if (opt_flag(L, idx, "disabled"))
        it->flags |= WM_MENU_DISABLED;
    if (opt_flag(L, idx, "checked"))
        it->flags |= WM_MENU_CHECKED;
    lua_getfield(L, idx, "key");
    if (!lua_isnil(L, -1)) {
        if (lua_type(L, -1) != LUA_TSTRING)
            luaL_error(L, "ui: a menu key is a string like 'Ctrl+O'");
        parse_key(L, lua_tostring(L, -1), &it->mods, &it->key);
    }
    lua_pop(L, 1);
    if (has_subitems(L, idx)) {   // a submenu's parent is not pickable
        size_t len = lua_rawlen(L, idx);
        for (size_t i = 2; i <= len; i++) {
            lua_rawgeti(L, idx, (lua_Integer)i);
            add_item(L, b, lua_gettop(L), depth + 1);
            lua_pop(L, 1);
        }
        return;
    }
    size_t k = lua_rawlen(L, b->map) + 1;
    lua_getfield(L, idx, "id");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushstring(L, label);
    }
    lua_rawseti(L, b->map, (lua_Integer)k);
    it->id = (uint16_t)(b->id_base + (int)k - 1);
}

size_t lui_menu_build(lua_State *L, int idx, bool bar, int id_base, wm_menu_item **items)
{
    idx = lua_absindex(L, idx);
    luaL_checktype(L, idx, LUA_TTABLE);
    build b = { .id_base = id_base, .maxdepth = bar ? 2 : 1 };
    b.items = lua_newuserdatauv(L, sizeof(wm_menu_item) * (WM_MENU_ITEMS_MAX + 1), 0);
    lua_newtable(L);
    b.map = lua_gettop(L);
    size_t len = lua_rawlen(L, idx);
    for (size_t i = 1; i <= len; i++) {
        lua_rawgeti(L, idx, (lua_Integer)i);
        int e = lua_gettop(L);
        if (bar) {
            if (lua_type(L, e) != LUA_TTABLE)
                luaL_error(L, "ui: a menu bar entry is a table {title, item...}");
            lua_rawgeti(L, e, 1);
            if (lua_type(L, -1) != LUA_TSTRING)
                luaL_error(L, "ui: a menu bar entry starts with its title");
            wm_menu_item *t = next_slot(L, &b);
            t->label = check_label(L, lua_tostring(L, -1));
            lua_pop(L, 1);
            size_t m = lua_rawlen(L, e);
            for (size_t j = 2; j <= m; j++) {
                lua_rawgeti(L, e, (lua_Integer)j);
                add_item(L, &b, lua_gettop(L), 1);
                lua_pop(L, 1);
            }
        } else {
            add_item(L, &b, e, 0);
        }
        lua_pop(L, 1);
    }
    *items = b.items;
    return b.n;
}
