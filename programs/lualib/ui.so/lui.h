// Lua binding of the widget library (task 9.2.14a), internal header. The
// module's files, one job each:
//   lui.c         luaopen_ui, the loop, timers, clipboard, theme, errors from callbacks
//   lui_object.c  widget userdata, the live-widget registry, properties, constructors
//   lui_kinds.c   the kinds' property and method tables (data)
//   lui_menu.c    Lua menu tables <-> wm_menu_item arrays, key strings
//   lui_dialog.c  dialogs, message box, input box
//   lui_custom.c  widgets written in Lua (message handlers), the drawing methods
//   lui_image.c   card images (objects that upload themselves again) and the image widget
//   lui_watch.c   fd watches (ui.watch) and the re-fire of buffered (dirty) targets
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "lauxlib.h"
#include "lua.h"
#include "ui.h"

#define LUI_META "ace.ui.widget"
#define LUI_MSG_BASE 1000        // handler keys of a custom widget's messages: LUI_MSG_BASE + UI_MSG_*
#define LUI_POPUP_ID_BASE 1000   // C menu ids: 1.. the window's bar, 1000.. a popup menu

typedef struct lui_kind lui_kind;
typedef enum { LUI_ALIVE, LUI_DYING, LUI_DEAD } lui_state;

// A widget's userdata. Its user value is a table: handlers by event number,
// "data", and shadows of write-only C state under names starting with '_'.
typedef struct {
    ui_widget *w;            // NULL once destroyed
    const lui_kind *kind;
    lui_state state;
} lui_obj;

typedef struct {
    const char *name;
    int (*get)(lua_State *L, lui_obj *o);                // pushes the value, returns 1
    void (*set)(lua_State *L, lui_obj *o, int vidx);     // NULL: read-only
} lui_prop;

typedef struct {
    const char *name;
    lua_CFunction fn;                                    // (self, ...) with self checked
} lui_meth;

typedef struct {
    const char *name;                                    // "onclick"
    int event;                                           // UI_CLICKED
} lui_hook;

struct lui_kind {
    const char *name;
    const lui_kind *base;                                // searched after this kind's own
    const lui_prop *props;                               // ends with name NULL; applied in order
    const lui_meth *meths;
    const lui_hook *hooks;
    const char *ckeys;                                   // creation-only keys, space separated
    // Create the widget (x, y, w, h already read); t is the constructor's table.
    ui_widget *(*create)(lua_State *L, ui_widget *parent, int x, int y, int w, int h, int t);
    bool top;                                            // a window: no x, y; w and h required
};

extern const lui_kind lui_kind_custom, lui_kind_image;
extern const lui_meth lui_draw_meths[];                  // on every widget, found after the kind's own
extern const lui_kind lui_kind_common, lui_kind_container, lui_kind_widget, lui_kind_window,
    lui_kind_dialog;

// lui.c
extern lua_State *lui_cur;                               // the state callbacks run on
void lui_enter(lua_State *L);
void lui_ensure_init(lua_State *L, const char *what);
void lui_raise_pending(lua_State *L);                    // re-raise a handler's error, if any
int lui_traceback(lua_State *L);
int lui_role(const char *name);                          // a theme role by name, -1 unknown
bool lui_pcall_result(lua_State *L, int nargs);          // fn and args on the stack; true if it returned true
void lui_pcall_handler(lua_State *L, int nargs);         // fn and args on the stack; keeps errors
void lui_set_pending(lua_State *L);                      // pops an error; kept if it is the first (ui_quit)
bool lui_has_pending(lua_State *L);
void lui_fail(lua_State *L, const char *what);           // raises "ui: what: <errno text>"
void lui_open_dialogs(lua_State *L);
void lui_open_images(lua_State *L);                      // ui.image
void lui_images_lost(lua_State *L);                      // the card lost its images: upload them again
void lui_image_unshow(lua_State *L, int idx);            // a widget stopped showing the image at idx
int lui_color_arg(lua_State *L, int idx);                // a palette index or a role name -> palette index                     // adds ui.dialog & co to the table on top
void lui_dialog_record(lua_State *L, ui_widget *w, int uv, int result);   // UI_DIALOG_DONE, before the handler
int lui_dialog_args(lua_State *L, int uv, int result);   // pushes the handler's arguments after the dialog
int lui_push_result(lua_State *L, int result);           // 1 or 2 values: the result, or nil and why

// lui_object.c
lui_obj *lui_check(lua_State *L, int idx);               // a live widget, else raises
lui_obj *lui_check_widget(lua_State *L, int idx);        // a widget userdata, dead or not
lui_obj *lui_opt(lua_State *L, int idx);                 // nil -> NULL, else lui_check
void lui_wrap(lua_State *L, ui_widget *w, const lui_kind *k);   // pushes the userdata
void lui_push(lua_State *L, ui_widget *w);               // the existing userdata or a 'widget'
void lui_push_uv(lua_State *L, int self);                // the user-value table of the userdata at self
void lui_set_handler(lua_State *L, int self, int event, int vidx);   // vidx nil removes it
void lui_cb(ui_widget *w, int event, void *arg, void *user);
void lui_construct(lua_State *L, const lui_kind *k, ui_widget *parent_or_null, int t);
void lui_reset_objects(lua_State *L);                    // after ui_exit
void lui_open_objects(lua_State *L);

// Shadows: C state the library can't read back, in the user-value table (the key
// without the '_'). They work on the widget at stack index 1, as every
// property function and method does.
lua_Integer lui_shadow_int(lua_State *L, const char *key, lua_Integer def);
void lui_shadow_set_int(lua_State *L, const char *key, lua_Integer v);
void lui_shadow_get(lua_State *L, const char *key);       // pushes (nil when none)
void lui_shadow_set(lua_State *L, const char *key);       // pops the value

// Argument checks for property values: the error names the property.
lua_Integer lui_arg_int(lua_State *L, int idx, const char *what);
bool lui_arg_bool(lua_State *L, int idx, const char *what);
const char *lui_arg_str(lua_State *L, int idx, const char *what);
int lui_arg_enum(lua_State *L, int idx, const char *what, const char *const *names);

// lui_watch.c
int lui_l_watch(lua_State *L);                           // ui.watch(target, events, fn)
void lui_open_watches(lua_State *L);
void lui_reset_watches(lua_State *L);                    // after ui_exit: every watch inactive
void lui_watches_lost(void);                             // the module state is closing
void lui_watch_after_handler(lua_State *L);              // after every Lua handler: re-fire dirty targets

// lui_menu.c
// Build the items of the table at idx: a menu bar (titles at depth 0) or a popup
// menu. The C ids start at id_base; map[cid - id_base + 1] = the Lua id is pushed as
// a table. Returns the item count; the items live in a userdata left on the
// stack under the map (stack: ..., items userdata, map table).
size_t lui_menu_build(lua_State *L, int idx, bool bar, int id_base, wm_menu_item **items);
// Key names ("f1", "enter", "pgup"...; matched case-insensitively) <-> USB HID codes.
int lui_key_hid(const char *name);                       // -1: unknown
const char *lui_hid_name(int hid);                       // NULL: none
