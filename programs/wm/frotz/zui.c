#include "zui.h"

#include <ace/audio.h>
#include <ace/config.h>
#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui.h"
#include "ui_font.h"
#include "zmap.h"
#include "zpick.h"
#include "zscreen.h"

#define WIN_W 640
#define WIN_H 400
#define KEYQ 300             // a pasted line (255 characters) fits
#define STORY_FILTER "Z-code stories|*.z1;*.z2;*.z3;*.z4;*.z5;*.z7;*.z8;*.zblorb;*.zblb|All files|*"

enum { M_OPEN = 1, M_RESTART, M_SAVE, M_RESTORE, M_QUIT, M_FONT, M_COPY, M_PASTE };

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *screen;
    int font;                   // the slot of font_name (ui_font_load)
    char font_name[UI_FONT_NAME_MAX];   // "0".."4" or an .fvf path: what [frotz] font holds
    int keys[KEYQ], nkeys;
    int line_pending, ended;
    ui_widget *pick_list;       // the story list while the picker runs (NULL otherwise)
    int picking, pick_row;      // pick_row: the chosen row, -1 while none, -2 for Esc
    void (*resize_cb)(void);
} z;

// ---- Config --------------------------------------------------------------------------------------

// [frotz] font: "0".."4" or the absolute path of an .fvf file (ui_font.h); else "0", with a warning.
static void config_font(char *out, size_t size)
{
    char buf[ACE_CONFIG_VALUE_MAX + 1];
    snprintf(out, size, "0");
    if (ace_config_get("frotz", "font", "", buf, sizeof buf) != 0 || buf[0] == '\0')
        return;
    bool builtin = buf[0] >= '0' && buf[0] <= '4' && buf[1] == '\0';
    if ((builtin || buf[0] == '/') && strlen(buf) < size)
        memcpy(out, buf, strlen(buf) + 1);   // (not snprintf: the buffers differ in size)
    else
        fprintf(stderr, "frotz: [frotz] font = %s: want 0..4 or a font file path, using 0\n", buf);
}

static void remember_font(const char *name)
{
    if (ace_config_set("frotz", "font", name) != 0)
        fprintf(stderr, "frotz: can't save [frotz] font: %s\n", strerror(errno));
}

// The slot for a font name; 0 when it does not load (ui_font_load logs why).
static int font_slot(const char *name)
{
    int slot = ui_font_load(name);
    return slot >= 0 ? slot : 0;
}

// ---- Keys and menus --------------------------------------------------------------------------------

static void push_key(int k)
{
    if (z.nkeys < KEYQ)
        z.keys[z.nkeys++] = k;
}

int zui_pop_key(void)
{
    if (z.nkeys == 0)
        return 0;
    int k = z.keys[0];
    memmove(z.keys, z.keys + 1, (size_t)(--z.nkeys) * sizeof z.keys[0]);
    return k;
}

static int on_key(const ui_key *k, void *user)
{
    (void)user;
    int key = zm_key(k->hid, k->mods, k->ch);
    if (key == 0)
        return 0;
    push_key(key);
    return 1;
}

void zui_set_line_pending(int on)
{
    z.line_pending = on;
}

void zui_set_ended(void)
{
    z.ended = 1;
}

// The game's own command, typed for the player (only while a line is being read).
static void type_command(const char *cmd)
{
    if (!z.line_pending) {
        ace_beep();
        return;
    }
    for (; *cmd; cmd++)
        push_key((unsigned char)*cmd);
    push_key(ZM_RETURN);
}

// The clipboard's first line into the input line, while one is being read. Control characters
// are dropped, and so is what the Z-machine cannot type (zm_key's range).
static void paste(void)
{
    if (!z.line_pending) {
        ace_beep();
        return;
    }
    char *s = ui_clip_text();
    if (s == NULL)
        return;
    size_t n = strcspn(s, "\r\n");
    for (size_t i = 0; i < n;) {
        int len;
        uint32_t ch = zt_utf8_decode(s + i, n - i, &len);
        i += (size_t)len;
        if (ch >= 32 && ch != 127 && !(ch >= 0x80 && ch < 0xA0) && ch <= 0xFFFF)
            push_key((int)ch);
    }
    free(s);
}

static void send_menu(void)
{
    static const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, 0, 0, "Open Story..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, M_RESTART, 0, 0, "Restart" },
        { 1, 0, M_SAVE, 0, 0, "Save..." },
        { 1, 0, M_RESTORE, 0, 0, "Restore..." },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
        { 1, 0, M_QUIT, 0, 0, "Quit" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_PASTE, WM_MOD_CTRL, 'v', "Paste" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_FONT, 0, 0, "Font..." },
    };
    ui_window_set_menu(z.win, items, sizeof items / sizeof items[0]);
}

static void quit_now(void)
{
    ui_exit();
    exit(0);
}

static void ask_quit(void)
{
    if (z.ended || z.picking)
        quit_now();
    if (ui_message_box_run(z.win, "Frotz", "Quit? Unsaved progress is lost.",
                           UI_MB_YES_NO | UI_MB_QUESTION | UI_MB_DEFAULT2) == UI_ID_YES)
        quit_now();
}

static void open_story(void)
{
    char path[256] = "/sys/zcode/";
    if (!zui_pick_story(path, sizeof path))
        return;
    char *argv[] = { "frotz", path, NULL };
    pid_t pid;
    int err = posix_spawn(&pid, "/sys/wm/frotz", NULL, NULL, argv, environ);
    if (err != 0) {
        char msg[300];
        snprintf(msg, sizeof msg, "Can't start frotz for %s: %s", path, strerror(err));
        zui_message(msg, 1);
    }
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    switch (*(int *)arg) {
    case M_OPEN: open_story(); break;
    case M_RESTART: type_command("restart"); break;
    case M_SAVE: type_command("save"); break;
    case M_RESTORE: type_command("restore"); break;
    case M_QUIT: ask_quit(); break;
    case M_COPY:
        if (!zs_copy(z.screen))
            ace_beep();
        break;
    case M_PASTE: paste(); break;
    case M_FONT: {
        char f[UI_FONT_NAME_MAX];
        snprintf(f, sizeof f, "%s", z.font_name);
        if (ui_font_dialog_run(z.win, NULL, f, sizeof f) == UI_ID_OK && strcmp(f, z.font_name) != 0) {
            snprintf(z.font_name, sizeof z.font_name, "%s", f);
            z.font = font_slot(f);
            zs_set_font(z.screen, z.font);
            remember_font(f);
        }
        break;
    }
    }
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ask_quit();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const ui_size *s = arg;
    ui_widget_move(z.screen, 0, 0, s->w, s->h);
    if (z.pick_list)
        ui_widget_move(z.pick_list, 0, 0, s->w, s->h);
}

static void on_screen_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (z.resize_cb)
        z.resize_cb();
}

void zui_on_resize(void (*cb)(void))
{
    z.resize_cb = cb;
}

// ---- Window and loop ---------------------------------------------------------------------------

int zui_open(const char *title)
{
    if (ui_init() < 0) {
        fprintf(stderr, "frotz: can't reach the window manager: %s\n", strerror(errno));
        return -1;
    }
    config_font(z.font_name, sizeof z.font_name);
    z.font = font_slot(z.font_name);
    z.win = ui_window_new(title, WIN_W, WIN_H, UI_RESIZABLE);
    z.screen = z.win ? zs_new(z.win, 0, 0, WIN_W, WIN_H, z.font) : NULL;
    if (z.screen == NULL) {
        fprintf(stderr, "frotz: can't build the window: %s\n", strerror(errno));
        ui_exit();
        return -1;
    }
    ui_on(z.win, UI_RESIZED, on_resized, NULL);
    ui_on(z.win, UI_MENU, on_menu, NULL);
    ui_on(z.win, UI_CLOSE, on_close, NULL);
    ui_on(z.screen, UI_CHANGED, on_screen_changed, NULL);
    zs_on_key(z.screen, on_key, NULL);
    send_menu();
    ui_widget_focus(z.screen);
    return 0;
}

void zui_close(void)
{
    ui_exit();
}

void zui_set_title(const char *title)
{
    ui_window_set_title(z.win, title);
}

void zui_size(int *rows, int *cols)
{
    zs_size(z.screen, rows, cols);
}

static void lost(void)
{
    fprintf(stderr, "frotz: lost the window manager: %s\n", strerror(errno));
    ui_exit();
    exit(1);
}

void zui_dispatch(void)
{
    if (ui_dispatch() < 0)
        lost();
}

void zui_wait(int ms)
{
    int t = ui_next_timeout();
    if (t >= 0 && (ms < 0 || t < ms))
        ms = t;
    struct pollfd p = { .fd = ui_fd(), .events = POLLIN };
    if (poll(&p, 1, ms) < 0 && errno != EINTR)
        lost();
    zui_dispatch();
}

// ---- Drawing -------------------------------------------------------------------------------------

void zui_lower_print(const char *utf8, size_t n, zs_pen pen)
{
    zs_lower_print(z.screen, utf8, n, pen);
}

void zui_lower_clear(zs_pen pen)
{
    zs_lower_clear(z.screen, pen);
}

void zui_upper_rows(int rows)
{
    zs_set_upper(z.screen, rows);
}

void zui_upper_put(int row, int col, const char *utf8, zs_pen pen)
{
    zs_upper_put(z.screen, row, col, utf8, pen);
}

void zui_upper_clear(zs_pen pen)
{
    zs_upper_clear(z.screen, pen);
}

void zui_input(const char *utf8, int caret)
{
    zs_set_input(z.screen, utf8, caret);
}

void zui_beep(void)
{
    ace_beep();
}

// ---- Dialogs -------------------------------------------------------------------------------------

void zui_message(const char *text, int error)
{
    ui_message_box_run(z.win, "Frotz", text, UI_MB_OK | (error ? UI_MB_ERROR : UI_MB_INFO));
}

int zui_file_dialog(int save, const char *title, const char *filter, char *path, size_t size)
{
    return ui_file_dialog_run(z.win, save ? UI_FILE_SAVE : UI_FILE_OPEN, title, filter, path, size) == UI_ID_OK;
}

int zui_pick_story(char *path, size_t size)
{
    return zui_file_dialog(0, "Open Story", STORY_FILTER, path, size);
}

// ---- The story picker ---------------------------------------------------------------------------

static void on_pick_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)event; (void)arg; (void)user;
    int row = ui_list_selected(w);
    if (row >= 0)
        z.pick_row = row;
}

static void on_pick_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    z.pick_row = -2;
}

int zui_pick_list(const char *dir, char *path, size_t size)
{
    zi_entry *stories = malloc(ZPICK_MAX * sizeof *stories);
    if (stories == NULL) {
        zui_message("Out of memory.", 1);
        return 0;
    }
    int n = zpick_scan(dir, stories, ZPICK_MAX);
    if (n <= 0) {
        char msg[300];
        if (n < 0)
            snprintf(msg, sizeof msg, "Can't read %s: %s", dir, strerror(errno));
        else
            snprintf(msg, sizeof msg, "No stories in %s.", dir);
        fprintf(stderr, "frotz: %s\n", msg);
        zui_message(msg, n < 0);
        free(stories);
        return 0;
    }
    int w, h;
    ui_widget_rect(z.screen, NULL, NULL, &w, &h);
    // Esc: a 1x1 button under the list, the window's cancel widget.
    ui_widget *esc = ui_button_new(z.win, 0, 0, 1, 1, "");
    ui_widget *list = ui_list_new(z.win, 0, 0, w, h, 0);
    if (esc == NULL || list == NULL) {
        fprintf(stderr, "frotz: can't build the story list: %s\n", strerror(errno));
        free(stories);
        return 0;
    }
    for (int i = 0; i < n; i++)
        ui_list_add(list, stories[i].title, i);
    ui_list_select(list, 0, true);
    ui_on(list, UI_ACTIVATE, on_pick_activate, NULL);
    ui_on(esc, UI_CLICKED, on_pick_cancel, NULL);
    ui_window_set_cancel(z.win, esc);
    ui_widget_show(z.screen, false);
    ui_widget_focus(list);
    z.pick_list = list;
    z.picking = 1;
    z.pick_row = -1;
    while (z.pick_row == -1)
        zui_wait(-1);
    z.picking = 0;
    z.pick_list = NULL;
    int row = z.pick_row;
    if (row >= 0)
        snprintf(path, size, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", stories[row].file);
    ui_window_set_cancel(z.win, NULL);
    ui_widget_destroy(list);
    ui_widget_destroy(esc);
    ui_widget_show(z.screen, true);
    ui_widget_focus(z.screen);
    free(stories);
    return row >= 0;
}
