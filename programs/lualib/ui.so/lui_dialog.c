// Dialogs, message boxes and input boxes. Blocking unless the table gives
// `ondone`: then the call returns the dialog at once and ondone(d, result[, text])
// runs when it ends.
#include <errno.h>
#include <string.h>

#include "lui.h"

static const char text_key;   // registry: the last input box's text

static const char *const result_names[] = { "ok", "cancel", "yes", "no" };   // UI_ID_OK..NO

// 1 value (the result), or 2: nil and why it was aborted.
int lui_push_result(lua_State *L, int result)
{
    if (result >= UI_ID_OK && result <= UI_ID_NO) {
        lua_pushstring(L, result_names[result - UI_ID_OK]);
        return 1;
    }
    if (result >= 0) {
        lua_pushinteger(L, result);
        return 1;
    }
    lua_pushnil(L);
    lua_pushstring(L, errno == ECONNRESET ? "disconnected" : "canceled");
    return 2;
}

// The input box's text lives only during UI_DIALOG_DONE: copy it before the handler.
void lui_dialog_record(lua_State *L, ui_widget *w, int uv, int result)
{
    lua_getfield(L, uv, "_inputbox");
    bool input = lua_toboolean(L, -1);
    lua_pop(L, 1);
    if (!input)
        return;
    const char *text = result == UI_ID_OK ? ui_input_box_text(w) : NULL;
    if (text != NULL)
        lua_pushstring(L, text);
    else
        lua_pushnil(L);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &text_key);
    lua_setfield(L, uv, "_text");
}

// The handler's arguments after the dialog: result (or nil, why), and for an
// input box that ended with OK, its text.
int lui_dialog_args(lua_State *L, int uv, int result)
{
    int n = lui_push_result(L, result);
    if (n == 1) {
        lua_getfield(L, uv, "_text");
        n++;
    }
    return n;
}

static int result_arg(lua_State *L, int idx)
{
    if (lua_type(L, idx) == LUA_TNUMBER) {
        lua_Integer r = lui_arg_int(L, idx, "result");
        if (r < 0 || (r >= UI_ID_OK && r <= UI_ID_NO))
            luaL_error(L, "ui: result %d is not valid (use 0, or 5 and more)", (int)r);
        return (int)r;
    }
    return UI_ID_OK + lui_arg_enum(L, idx, "result", (const char *const[]){ "ok", "cancel", "yes", "no", NULL });
}

// Keys of a table argument that this call knows.
static void known_keys(lua_State *L, int t, const char *what, const char *const *keys)
{
    lua_pushnil(L);
    while (lua_next(L, t) != 0) {
        lua_pop(L, 1);
        const char *k = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : NULL;
        bool ok = false;
        for (int i = 0; k != NULL && keys[i] != NULL; i++)
            ok = ok || strcmp(keys[i], k) == 0;
        if (!ok)
            luaL_error(L, "ui: no property '%s' in %s", k != NULL ? k : "?", what);
    }
}

static ui_window *owner_of(lua_State *L, int t)
{
    lua_getfield(L, t, "owner");
    lui_obj *o = lui_opt(L, -1);
    if (o != NULL && o->kind != &lui_kind_window && o->kind != &lui_kind_dialog)
        luaL_error(L, "ui: owner must be a window");
    ui_window *w = o != NULL ? o->w : NULL;
    lua_pop(L, 1);
    return w;
}

static const char *opt_str(lua_State *L, int t, const char *name, const char *def)
{
    lua_getfield(L, t, name);
    const char *s = def;
    if (!lua_isnil(L, -1))
        s = lui_arg_str(L, -1, name);
    lua_pop(L, 1);   // the table anchors the string
    return s;
}

// ---- ui.dialog -------------------------------------------------------------------------------------

static ui_widget *create_dialog(lua_State *L, ui_widget *parent, int x, int y, int w, int h, int t)
{
    (void)parent;
    (void)x;
    (void)y;
    ui_window *owner = owner_of(L, t);
    const char *title = opt_str(L, t, "title", "");
    lua_getfield(L, t, "resizable");
    unsigned flags = lua_toboolean(L, -1) ? UI_RESIZABLE : 0;
    lua_pop(L, 1);
    lui_ensure_init(L, "ui.dialog");
    return ui_dialog_new(owner, title, w, h, flags);
}

static int m_run(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    lua_State *saved = lui_cur;
    lui_cur = L;
    int r = ui_dialog_run(o->w);
    int err = errno;
    lui_cur = saved;
    lui_raise_pending(L);
    if (r < 0 && err == EINVAL)
        luaL_error(L, "ui: run: not a dialog that is open");
    errno = err;
    return lui_push_result(L, r);
}

static int m_close(lua_State *L)
{
    lui_obj *o = lui_check(L, 1);
    int r = result_arg(L, 2);
    lua_State *saved = lui_cur;
    lui_cur = L;
    int rc = ui_dialog_end(o->w, r);
    int err = errno;
    lui_cur = saved;
    lui_raise_pending(L);
    if (rc < 0) {
        errno = err;
        lui_fail(L, "close");
    }
    return 0;
}

static const lui_meth dialog_meths[] = { { "run", m_run }, { "close", m_close }, { NULL, NULL } };
static const lui_hook dialog_hooks[] = { { "ondone", UI_DIALOG_DONE }, { NULL, 0 } };

const lui_kind lui_kind_dialog = {
    .name = "dialog", .base = &lui_kind_window, .meths = dialog_meths, .hooks = dialog_hooks,
    .ckeys = "owner", .create = create_dialog, .top = true,
};

static int l_dialog(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lui_construct(L, &lui_kind_dialog, NULL, 1);
    return 1;
}

// ---- Message and input boxes ----------------------------------------------------------------------------

// A finished box: blocking (no ondone) -> run it and return its result; else the box.
static int finish_box(lua_State *L, int box, bool input, int t)
{
    lui_obj *o = lua_touserdata(L, box);
    lua_getfield(L, t, "ondone");
    bool async = !lua_isnil(L, -1);
    if (async) {
        lui_set_handler(L, box, UI_DIALOG_DONE, -1);
        lua_pop(L, 1);
        lua_pushvalue(L, box);
        return 1;
    }
    lua_pop(L, 1);
    lua_State *saved = lui_cur;
    lui_cur = L;
    int r = ui_dialog_run(o->w);
    int err = errno;
    lui_cur = saved;
    lui_raise_pending(L);
    errno = err;
    if (r < 0 && err == EINVAL)
        lui_fail(L, "run");
    if (input && r >= 0) {
        if (r == UI_ID_OK) {   // the text recorded when the box ended
            lua_rawgetp(L, LUA_REGISTRYINDEX, &text_key);
            return 1;
        }
        lua_pushnil(L);
        lua_pushstring(L, "cancel");
        return 2;
    }
    return lui_push_result(L, r);
}

static int l_message_box(lua_State *L)
{
    static const char *const keys[] = { "owner", "title", "text", "buttons", "icon", "default",
                                        "ondone", NULL };
    static const char *const buttons[] = { "ok", "okcancel", "yesno", "yesnocancel", NULL };
    static const char *const icons[] = { "none", "info", "warning", "error", "question", NULL };
    luaL_checktype(L, 1, LUA_TTABLE);
    known_keys(L, 1, "message_box", keys);
    ui_window *owner = owner_of(L, 1);
    const char *title = opt_str(L, 1, "title", "");
    const char *text = opt_str(L, 1, "text", NULL);
    if (text == NULL)
        luaL_error(L, "ui: message_box: text is required");
    unsigned flags = 0;
    lua_getfield(L, 1, "buttons");
    if (!lua_isnil(L, -1)) {
        static const unsigned set[] = { UI_MB_OK, UI_MB_OK_CANCEL, UI_MB_YES_NO, UI_MB_YES_NO_CANCEL };
        flags |= set[lui_arg_enum(L, -1, "buttons", buttons)];
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "icon");
    if (!lua_isnil(L, -1)) {
        static const unsigned set[] = { 0, UI_MB_INFO, UI_MB_WARNING, UI_MB_ERROR, UI_MB_QUESTION };
        flags |= set[lui_arg_enum(L, -1, "icon", icons)];
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "default");
    if (!lua_isnil(L, -1)) {
        lua_Integer d = lui_arg_int(L, -1, "default");
        if (d < 1 || d > 3)
            luaL_error(L, "ui: message_box: default is 1, 2 or 3");
        flags |= d == 2 ? UI_MB_DEFAULT2 : d == 3 ? UI_MB_DEFAULT3 : 0;
    }
    lua_pop(L, 1);
    lui_ensure_init(L, "ui.message_box");
    ui_window *box = ui_message_box(owner, title, text, flags, lui_cb, NULL);
    if (box == NULL)
        lui_fail(L, "message_box");
    lui_wrap(L, box, &lui_kind_dialog);
    return finish_box(L, lua_gettop(L), false, 1);
}

static int l_input_box(lua_State *L)
{
    static const char *const keys[] = { "owner", "title", "prompt", "text", "password", "ondone", NULL };
    luaL_checktype(L, 1, LUA_TTABLE);
    known_keys(L, 1, "input_box", keys);
    ui_window *owner = owner_of(L, 1);
    const char *title = opt_str(L, 1, "title", "");
    const char *prompt = opt_str(L, 1, "prompt", NULL);
    const char *initial = opt_str(L, 1, "text", NULL);
    lua_getfield(L, 1, "password");
    unsigned flags = lua_toboolean(L, -1) ? UI_IB_PASSWORD : 0;
    lua_pop(L, 1);
    lui_ensure_init(L, "ui.input_box");
    ui_window *box = ui_input_box(owner, title, prompt, initial, flags, lui_cb, NULL);
    if (box == NULL)
        lui_fail(L, "input_box");
    lui_wrap(L, box, &lui_kind_dialog);
    int self = lua_gettop(L);
    lui_push_uv(L, self);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "_inputbox");
    lua_pop(L, 1);
    return finish_box(L, self, true, 1);
}

void lui_open_dialogs(lua_State *L)
{
    static const luaL_Reg functions[] = {
        { "dialog", l_dialog }, { "message_box", l_message_box }, { "input_box", l_input_box },
        { NULL, NULL },
    };
    luaL_setfuncs(L, functions, 0);
}
