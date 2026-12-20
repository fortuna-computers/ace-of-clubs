// mdview: the Markdown viewer (task 9.11). One Markdown file in a window,
// read-only, on the Markdown view widget. Links to other .md files open
// another mdview; Open in Editor hands the file to the editor.
//
//   mdview [file]
#include <ace/path.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wm_client.h>

#include "mdview_link.h"
#include "ui.h"
#include "ui_view.h"
#include <file_util.h>
#include <path_util.h>

#define MDV_EDITOR "/sys/wm/notepad"   // the one place to switch to the IDE
#define MDV_SELF "/sys/wm/mdview"
#define MDV_HELP "/sys/wm/help"
#define MDV_HELP_PAGE "user/apps/gui/mdview.md"
#define WIN_W 480
#define WIN_H 320
#define HID_F5 0x3E

enum { M_OPEN = 1, M_EDIT, M_RELOAD, M_CLOSE, M_COPY, M_SELALL, M_HELP, M_THEME };

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *md;
    ui_widget *status;
    int status_h;               // its height; it is under the page after a form was submitted (17.3f); hidden before
    char path[ACE_PATH_SIZE];   // the page shown; "" before the first one
} app;

static void say(unsigned icon, const char *fmt, const char *a, const char *b)
{
    char text[PATH_MAX + 80];
    snprintf(text, sizeof text, fmt, a, b);
    ui_message_box_run(app.win, "Viewer", text, UI_MB_OK | icon);
}

static bool read_only(const char *path)
{
    return strncmp(path, "/sys/", 5) == 0 || strcmp(path, "/sys") == 0;
}

// The menu bar; Open in Editor is greyed for a page under /sys.
static void send_menu(void)
{
    unsigned edit = app.path[0] == '\0' || read_only(app.path) ? WM_MENU_DISABLED : 0;
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, WM_MOD_CTRL, 'o', "Open..." },
        { 1, edit, M_EDIT, WM_MOD_CTRL, 'e', "Open in Editor" },
        { 1, 0, M_RELOAD, 0, WM_KEY_HID(HID_F5), "Reload" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_CLOSE, WM_MOD_CTRL, 'w', "Close" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
        { 0, 0, 0, 0, 0, "Help" },
        { 1, 0, M_HELP, 0, 0, "About the viewer" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

// ---- Programs we start ------------------------------------------------------------------------

// Children are not waited for: a timer reaps them (as the file manager does).
static void reap(int id, void *user)
{
    (void)id;
    (void)user;
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
}

// 0, or an errno value.
static int start(char *const argv[])
{
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    pid_t pid;
    int err = posix_spawn(&pid, argv[0], NULL, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    return err;
}

static void start_or_say(char *const argv[])
{
    int err = start(argv);
    if (err != 0)
        say(UI_MB_ERROR, "Can't start %s: %s", argv[0], strerror(err));
}

// ---- Loading ------------------------------------------------------------------------------------

// Images are answered from files next to the page (a path with no page yet: the current folder).
static void images_dir(const char *page)
{
    char dir[ACE_PATH_SIZE];
    snprintf(dir, sizeof dir, "%s", page);
    char *slash = strrchr(dir, '/');
    if (slash == NULL)
        strcpy(dir, ".");
    else if (slash == dir)
        slash[1] = '\0';
    else
        *slash = '\0';
    if (ui_view_images_from_files(app.md, dir) < 0)
        fprintf(stderr, "mdview: images: %s\n", strerror(errno));
}

// Show path (absolute or relative to cwd). On failure an error box and the old page stays.
static bool load(const char *arg)
{
    char cwd[PATH_MAX], path[ACE_PATH_SIZE];
    if (getcwd(cwd, sizeof cwd) == NULL)
        strcpy(cwd, "/");
    size_t len = 0;
    char *text = NULL;
    if (!ace_path_resolve(cwd, arg, path, sizeof path))
        errno = ENAMETOOLONG;
    else
        text = file_read_all(path, 0, &len);
    if (text == NULL) {
        say(UI_MB_ERROR, "Can't open %s: %s", arg, strerror(errno));
        return false;
    }
    // The images are asked for during set_text, so the folder comes first.
    images_dir(path);
    errno = 0;
    size_t plen = strlen(path);
    bool html = (plen > 5 && strcasecmp(path + plen - 5, ".html") == 0)
             || (plen > 4 && strcasecmp(path + plen - 4, ".htm") == 0);
    int r = html ? ui_view_set_html(app.md, text, len, NULL) : ui_view_set_markdown(app.md, text, len);
    int e = errno != 0 ? errno : ENOMEM;     // its only documented error
    free(text);
    if (r < 0) {
        images_dir(app.path);
        say(UI_MB_ERROR, "Can't show %s: %s", arg, strerror(e));
        return false;
    }
    snprintf(app.path, sizeof app.path, "%s", path);
    char title[PATH_MAX + 16];
    const char *page = html ? ui_view_title(app.md) : "";
    snprintf(title, sizeof title, "%s - Viewer", page[0] != '\0' ? page : path_base(path));
    ui_window_set_title(app.win, title);
    send_menu();
    return true;
}

// 1: a page was loaded; 0: the user cancelled; -1: the file failed to load (the box said why).
static int open_dialog(void)
{
    char path[ACE_PATH_SIZE];
    snprintf(path, sizeof path, "%s", app.path);
    int r = ui_file_dialog_run(app.win, UI_FILE_OPEN, "Open", "Markdown and HTML|*.md;*.html;*.htm|All files|*", path, sizeof path);
    if (r != UI_ID_OK)
        return 0;
    return load(path) ? 1 : -1;
}

static void reload(void)
{
    int y = ui_view_scroll(app.md);
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s", app.path);
    if (path[0] != '\0' && load(path))
        ui_view_set_scroll(app.md, y);
}

// ---- Links ----------------------------------------------------------------------------------------

static void follow(const char *target)
{
    size_t n = 0;
    switch (ml_classify(target, &n)) {
    case ML_ANCHOR:
        ui_view_scroll_to_anchor(app.md, target + 1);   // ENOENT: nothing to do
        return;
    case ML_MD: {
        char rel[PATH_MAX], dir[PATH_MAX], path[ACE_PATH_SIZE];
        snprintf(rel, sizeof rel, "%.*s", (int)n, target);
        snprintf(dir, sizeof dir, "%s", app.path);
        char *slash = strrchr(dir, '/');
        if (slash != NULL)
            slash[slash == dir ? 1 : 0] = '\0';
        if (!ace_path_resolve(dir, rel, path, sizeof path)) {
            say(UI_MB_ERROR, "Can't open link: %s%s", target, "");
            return;
        }
        char *argv[] = { MDV_SELF, path, NULL };
        start_or_say(argv);
        return;
    }
    default:
        say(UI_MB_INFO, "Can't open link: %s%s", target, "");
    }
}

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    follow(((const ui_view_link *)arg)->target);
}

// ---- Window ---------------------------------------------------------------------------------------

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_OPEN:
        open_dialog();
        break;
    case M_EDIT:
        if (app.path[0] != '\0' && !read_only(app.path)) {
            char *argv[] = { MDV_EDITOR, app.path, NULL };
            start_or_say(argv);
        }
        break;
    case M_RELOAD:
        reload();
        break;
    case M_CLOSE:
        ui_quit();
        break;
    case M_COPY:
        ui_widget_edit(app.md, UI_EDIT_COPY);    // 0 with nothing selected: harmless
        break;
    case M_SELALL:
        ui_widget_edit(app.md, UI_EDIT_SELECT_ALL);
        break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "mdview", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.md, &t);
        break;
    }
    case M_HELP: {
        char *argv[] = { MDV_HELP, MDV_HELP_PAGE, NULL };
        start_or_say(argv);
        break;
    }
    }
}

// The page fills the window; the status line takes its bottom strip while it shows.
static void place(int w, int h)
{
    int sh = app.status != NULL && ui_widget_visible(app.status) ? app.status_h : 0;
    ui_widget_move(app.md, 0, 0, w, h - sh);
    if (sh > 0)
        ui_widget_move(app.status, 4, h - sh, w - 8, sh);
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    place(s->w, s->h);
}

// 17.3f: the viewer sends nothing; it shows what the form would send ("POST action: data").
static void on_form(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_view_submit *f = arg;
    char text[400];
    snprintf(text, sizeof text, "%s %s: %s", f->method, f->action[0] != '\0' ? f->action : "(this page)", f->data);
    ui_widget_set_text(app.status, text);
    ui_widget_show(app.status, true);
    int x, y, ww, wh;
    ui_widget_rect(app.win, &x, &y, &ww, &wh);
    place(ww, wh);
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: mdview [file]\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "mdview: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.win = ui_window_new("Viewer", WIN_W, WIN_H, UI_RESIZABLE);
    app.md = app.win != NULL ? ui_view_new(app.win, 0, 0, WIN_W, WIN_H, 0) : NULL;
    if (app.md == NULL) {
        fprintf(stderr, "mdview: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_text_theme theme;
    ui_theme_for("mdview", "light", &theme);
    ui_view_set_theme(app.md, &theme);
    app.status = ui_label_new(app.win, 4, WIN_H, WIN_W - 8, 0, "form");
    if (app.status != NULL) {
        int x, y, w, h;
        ui_widget_rect(app.status, &x, &y, &w, &h);
        app.status_h = h;
        ui_widget_show(app.status, false);
    }
    ui_on(app.md, UI_LINK, on_link, NULL);
    ui_on(app.md, UI_FORM, on_form, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_timer(1000, true, reap, NULL);
    send_menu();
    ui_widget_focus(app.md);

    // No file, or one that can't be read: the Open dialog until a page shows. Cancel exits
    // (0 when nothing was asked for, 1 after a failure).
    bool ok = argc == 2 ? load(argv[1]) : false;
    int code = argc == 2 ? 1 : 0;
    while (!ok) {
        int r = open_dialog();
        if (r == 0) {
            ui_exit();
            return code;
        }
        ok = r > 0;
    }
    ui_run();
    ui_exit();
    return 0;
}
