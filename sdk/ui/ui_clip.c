// The clipboard (ui.h, task 9.2.13): text over the WM's clipboard
// (ui_backend.h), ui_widget_edit, and what the text field and area share
// for their editing commands: the keys, the paste filter, the built-in
// right-click menu.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define HID_C 0x06
#define HID_V 0x19
#define HID_X 0x1B
#define HID_Y 0x1C
#define HID_Z 0x1D
#define HID_BACKSPACE 0x2A
#define HID_INSERT 0x49
#define HID_DELETE 0x4C

int ui_clip_set_text(const char *utf8, size_t n)
{
    if (utf8 == NULL && n > 0)
        return ui__fail("ui_clip_set_text", EINVAL, "no text (NULL)");
    if (uib_clip_set(WM_CLIP_TEXT, utf8, n) < 0)
        return ui__fail("ui_clip_set_text", errno, "%zu bytes: %s", n, strerror(errno));
    return 0;
}

char *ui_clip_text(void)
{
    uint8_t type = 0;
    size_t n = 0;
    char *text = uib_clip_get(&type, &n);
    if (text == NULL) {
        ui__fail("ui_clip_text", errno, "%s", strerror(errno));
        return NULL;
    }
    if (type == WM_CLIP_TEXT)
        return text;
    free(text);   // not text: reads as empty
    text = strdup("");
    if (text == NULL)
        ui__fail("ui_clip_text", ENOMEM, "out of memory");
    return text;
}

int ui_widget_edit(ui_widget *w, ui_edit_cmd cmd)
{
    if (!ui__alive(w, "ui_widget_edit"))
        return -1;
    if (cmd < UI_EDIT_CUT || cmd > UI_EDIT_REDO)
        return ui__fail("ui_widget_edit", EINVAL, "unknown command %d", (int)cmd);
    return ui__send(w, UI_MSG_EDIT, &cmd);
}

int ui_widget_can_edit(ui_widget *w, ui_edit_cmd cmd)
{
    if (!ui__alive(w, "ui_widget_can_edit"))
        return -1;
    if (cmd < UI_EDIT_CUT || cmd > UI_EDIT_REDO)
        return ui__fail("ui_widget_can_edit", EINVAL, "unknown command %d", (int)cmd);
    return ui__send(w, UI_MSG_CAN_EDIT, &cmd) > 0 ? 1 : 0;
}

int ui__undo_key(const ui_key *k)
{
    if (k->mods == UI_MOD_CTRL) {
        if (k->hid == HID_Z)
            return UI_EDIT_UNDO;
        if (k->hid == HID_Y)
            return UI_EDIT_REDO;
    } else if (k->mods == UI_MOD_ALT && k->hid == HID_BACKSPACE) {
        return UI_EDIT_UNDO;
    }
    return -1;
}

int ui__clip_key(const ui_key *k)
{
    if (k->mods == UI_MOD_CTRL) {
        switch (k->hid) {
        case HID_X:
            return UI_EDIT_CUT;
        case HID_C:
        case HID_INSERT:
            return UI_EDIT_COPY;
        case HID_V:
            return UI_EDIT_PASTE;
        }
    } else if (k->mods == UI_MOD_SHIFT) {
        if (k->hid == HID_DELETE)
            return UI_EDIT_CUT;
        if (k->hid == HID_INSERT)
            return UI_EDIT_PASTE;
    }
    return -1;
}

// s filtered in place (it only shrinks), as ui__clip_paste_text says.
static void filter(char *s, bool multiline)
{
    char *d = s;
    for (const char *p = s; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\r' || c == '\n') {
            if (c == '\r' && p[1] == '\n')
                p++;
            *d++ = multiline ? '\n' : ' ';
        } else if (c == '\t' && multiline) {
            *d++ = '\t';
        } else if (c >= 0x20 && c != 0x7F) {
            *d++ = (char)c;
        }
    }
    *d = '\0';
}

char *ui__clip_paste_text(bool multiline, size_t room)
{
    char *text = ui_clip_text();
    if (text == NULL)
        return NULL;
    filter(text, multiline);
    size_t cut = 0;
    while (text[cut] != '\0' && ui__utf8_next(text, cut) <= room)
        cut = ui__utf8_next(text, cut);
    text[cut] = '\0';
    return text;
}

// can_undo: 1 or 0 shows an Undo item (enabled or not) above the rest; -1 none.
static int menu(ui_widget *w, const ui_context *c, int can_undo, bool can_cut, bool can_copy,
                bool can_paste)
{
    wm_menu_item items[] = {
        { .id = UI_EDIT_UNDO + 1, .flags = can_undo > 0 ? 0 : WM_MENU_DISABLED,
          .mods = WM_MOD_CTRL, .key = 'Z', .label = "Undo" },
        { .flags = WM_MENU_SEPARATOR },
        { .id = UI_EDIT_CUT + 1, .flags = can_cut ? 0 : WM_MENU_DISABLED, .mods = WM_MOD_CTRL,
          .key = 'X', .label = "Cut" },
        { .id = UI_EDIT_COPY + 1, .flags = can_copy ? 0 : WM_MENU_DISABLED,
          .mods = WM_MOD_CTRL, .key = 'C', .label = "Copy" },
        { .id = UI_EDIT_PASTE + 1, .flags = can_paste ? 0 : WM_MENU_DISABLED,
          .mods = WM_MOD_CTRL, .key = 'V', .label = "Paste" },
        { .flags = WM_MENU_SEPARATOR },
        { .id = UI_EDIT_SELECT_ALL + 1, .mods = WM_MOD_CTRL, .key = 'A', .label = "Select All" },
    };
    int skip = can_undo < 0 ? 2 : 0;
    return ui_popup_menu(w, c->x, c->y, items + skip, sizeof items / sizeof items[0] - skip);
}

int ui__clip_menu(ui_widget *w, const ui_context *c, bool can_cut, bool can_copy,
                  bool can_paste)
{
    return menu(w, c, -1, can_cut, can_copy, can_paste);
}

int ui__clip_menu_undo(ui_widget *w, const ui_context *c, bool can_undo, bool can_cut,
                       bool can_copy, bool can_paste)
{
    return menu(w, c, can_undo, can_cut, can_copy, can_paste);
}

int ui__clip_menu_cmd(int id)
{
    return id >= UI_EDIT_CUT + 1 && id <= UI_EDIT_REDO + 1 ? id - 1 : -1;
}
