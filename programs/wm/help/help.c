// help: the documentation in /sys/doc (task 9.12c). A tree on the left, built
// from README.md's list of links (help_tree.h), and the page on the right in
// the Markdown view. Read-only, with Back and Forward.
//
//   help [page]       page: relative to /sys/doc, may end in #anchor
#include <ace/path.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wm_client.h>

#include "help_tree.h"
#include "ui.h"
#include "ui_view.h"
#include <file_util.h>
#include <path_util.h>

#define HELP_ROOT "/sys/doc"
#define HELP_INDEX "README.md"
#define HIST_MAX 32
#define WIN_W 560
#define WIN_H 360
#define HID_LEFT 0x50
#define HID_RIGHT 0x4F
#define HID_HOME 0x4A

enum { M_BACK = 1, M_FORWARD, M_CONTENTS, M_CLOSE, M_COPY, M_SELALL, M_TREE, M_THEME };

typedef struct {
    char page[ACE_PATH_SIZE];   // relative to HELP_ROOT, no #anchor
    int scroll;
} hist_entry;

static struct {
    ui_window *win;
    ui_widget *tree, *md;
    help_node *nodes;                // the parsed README
    help_node contents;              // the first node: the README itself
    char cur[ACE_PATH_SIZE];         // the page shown; "" before the first one
    hist_entry back[HIST_MAX], fwd[HIST_MAX];
    int nback, nfwd;
    int win_w, win_h;                // the last size, for layout()
    bool tree_shown;                 // View > Show Tree
} app;

static void say(unsigned icon, const char *fmt, const char *a, const char *b)
{
    char text[PATH_MAX + 80];
    snprintf(text, sizeof text, fmt, a, b);
    ui_message_box_run(app.win, "Help", text, UI_MB_OK | icon);
}

// ---- Files --------------------------------------------------------------------------------------

// ---- Tree <-> pages -------------------------------------------------------------------------------

// Does a node's page (as written, maybe with #anchor) name file (no anchor)?
static bool names_file(const char *page, const char *file)
{
    size_t n = strcspn(page, "#");
    return strlen(file) == n && strncmp(page, file, n) == 0;
}

static ui_tree_node *find_in(ui_tree_node *parent, const char *file)
{
    int n = ui_tree_child_count(app.tree, parent);
    for (int i = 0; i < n; i++) {
        ui_tree_node *c = ui_tree_child(app.tree, parent, i);
        const help_node *h = (const help_node *)ui_tree_data(app.tree, c);
        if (h != NULL && names_file(h->page, file))
            return c;
        ui_tree_node *deep = find_in(c, file);
        if (deep != NULL)
            return deep;
    }
    return NULL;
}

static void add_nodes(ui_tree_node *parent, help_node *n)
{
    for (; n != NULL; n = n->next) {
        ui_tree_node *t = ui_tree_add(app.tree, parent, n->text, (intptr_t)n);
        if (t != NULL)
            add_nodes(t, n->child);
    }
}

// ---- Menu and history -----------------------------------------------------------------------------

static void send_menu(void)
{
    const wm_menu_item items[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_CLOSE, WM_MOD_CTRL, 'w', "Close" },
        { 0, 0, 0, 0, 0, "Edit" },
        { 1, 0, M_COPY, WM_MOD_CTRL, 'c', "Copy" },
        { 1, 0, M_SELALL, WM_MOD_CTRL, 'a', "Select All" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, app.tree_shown ? WM_MENU_CHECKED : 0, M_TREE, WM_MOD_CTRL, 'b', "Show Tree" },
        { 1, 0, M_THEME, 0, 0, "Theme..." },
        { 0, 0, 0, 0, 0, "Go" },
        { 1, app.nback > 0 ? 0 : WM_MENU_DISABLED, M_BACK, WM_MOD_ALT, WM_KEY_HID(HID_LEFT), "Back" },
        { 1, app.nfwd > 0 ? 0 : WM_MENU_DISABLED, M_FORWARD, WM_MOD_ALT, WM_KEY_HID(HID_RIGHT), "Forward" },
        { 1, 0, M_CONTENTS, WM_MOD_ALT, WM_KEY_HID(HID_HOME), "Contents" },
    };
    ui_window_set_menu(app.win, items, sizeof items / sizeof items[0]);
}

static void push(hist_entry *list, int *n, const char *page, int scroll)
{
    if (*n == HIST_MAX) {   // the oldest goes
        memmove(list, list + 1, (HIST_MAX - 1) * sizeof *list);
        (*n)--;
    }
    snprintf(list[*n].page, sizeof list[*n].page, "%s", page);
    list[*n].scroll = scroll;
    (*n)++;
}

// ---- Showing a page --------------------------------------------------------------------------------

enum { NAV_NEW, NAV_BACK, NAV_FORWARD };   // how the page is reached; decides the history

// Pictures are answered from files next to the page.
static void images_dir(const char *page)
{
    char dir[ACE_PATH_SIZE + 16];
    snprintf(dir, sizeof dir, "%s/%s", HELP_ROOT, page);
    char *slash = strrchr(dir, '/');
    *slash = '\0';
    if (ui_view_images_from_files(app.md, dir) < 0)
        fprintf(stderr, "help: images: %s\n", strerror(errno));
}

// Show page (relative to HELP_ROOT; anchor NULL: use scroll). On failure an error box and
// the old page stays. false then.
static bool show(const char *page, const char *anchor, int scroll, int how)
{
    char path[ACE_PATH_SIZE];
    snprintf(path, sizeof path, "%s/%s", HELP_ROOT, page);
    size_t len = 0;
    char *text = file_read_all(path, 0, &len);
    if (text == NULL) {
        say(UI_MB_ERROR, "Can't open page: %s%s", strerror(errno), "");
        return false;
    }
    int before = ui_view_scroll(app.md);
    // The images are asked for during set_text, so the page's folder comes first.
    images_dir(page);
    int r = ui_view_set_markdown(app.md, text, len);
    int e = errno;
    free(text);
    if (r < 0) {
        images_dir(app.cur);
        say(UI_MB_ERROR, "Can't open page: %s%s", strerror(e), "");
        return false;
    }
    if (app.cur[0] != '\0') {
        if (how == NAV_NEW) {
            push(app.back, &app.nback, app.cur, before);
            app.nfwd = 0;
        } else if (how == NAV_BACK) {
            push(app.fwd, &app.nfwd, app.cur, before);
        } else {
            push(app.back, &app.nback, app.cur, before);
        }
    }
    snprintf(app.cur, sizeof app.cur, "%s", page);
    if (anchor != NULL && anchor[0] != '\0')
        ui_view_scroll_to_anchor(app.md, anchor);
    else
        ui_view_set_scroll(app.md, scroll);

    ui_tree_node *node = strcmp(page, HELP_INDEX) == 0 ? ui_tree_child(app.tree, NULL, 0) : find_in(NULL, page);
    const char *name = NULL;
    if (node != NULL) {
        name = ui_tree_text(app.tree, node);
        ui_tree_show(app.tree, node);
    } else if (ui_view_heading_count(app.md) > 0) {
        ui_view_heading(app.md, 0, NULL, &name, NULL);
    }
    ui_tree_select(app.tree, node);
    char title[PATH_MAX + 16];
    snprintf(title, sizeof title, "Help - %s", name != NULL ? name : path_base(page));
    ui_window_set_title(app.win, title);
    send_menu();
    return true;
}

// Split "page#anchor" in place; the anchor ("" when none).
static const char *split_anchor(char *s)
{
    char *h = strchr(s, '#');
    if (h == NULL)
        return "";
    *h = '\0';
    return h + 1;
}

static void go_history(hist_entry *from, int *nfrom, int how)
{
    if (*nfrom == 0)
        return;
    hist_entry e = from[--*nfrom];
    if (!show(e.page, NULL, e.scroll, how))
        (*nfrom)++;   // couldn't go: keep the entry
}

// ---- Links -----------------------------------------------------------------------------------------

static bool has_scheme(const char *s)
{
    size_t i = 0;
    while (s[i] >= 'a' && s[i] <= 'z')
        i++;
    return i > 0 && s[i] == ':';
}

static void follow(const char *target)
{
    if (target[0] == '#') {
        int before = ui_view_scroll(app.md);
        if (ui_view_scroll_to_anchor(app.md, target + 1) == 0) {
            push(app.back, &app.nback, app.cur, before);
            app.nfwd = 0;
            send_menu();
        }
        return;
    }
    char rel[ACE_PATH_SIZE];
    snprintf(rel, sizeof rel, "%s", target);
    const char *anchor = split_anchor(rel);
    size_t n = strlen(rel);
    if (has_scheme(target) || n < 3 || strcmp(rel + n - 3, ".md") != 0) {
        say(UI_MB_INFO, "External link: %s%s", target, "");
        return;
    }
    char dir[ACE_PATH_SIZE + 16], path[ACE_PATH_SIZE];
    snprintf(dir, sizeof dir, "%s/%s", HELP_ROOT, app.cur);
    char *slash = strrchr(dir, '/');
    *slash = '\0';
    if (!ace_path_resolve(dir, rel, path, sizeof path) ||
        strncmp(path, HELP_ROOT "/", sizeof HELP_ROOT) != 0) {
        say(UI_MB_INFO, "External link: %s%s", target, "");
        return;
    }
    show(path + sizeof HELP_ROOT, anchor, 0, NAV_NEW);
}

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    follow(((const ui_view_link *)arg)->target);
}

// ---- Window ----------------------------------------------------------------------------------------

static void on_tree(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ui_tree_node *sel = ui_tree_selected(app.tree);
    const help_node *h = sel != NULL ? (const help_node *)ui_tree_data(app.tree, sel) : NULL;
    if (h == NULL)
        return;
    char page[ACE_PATH_SIZE];
    snprintf(page, sizeof page, "%s", h->page);
    const char *anchor = split_anchor(page);
    if (strcmp(page, app.cur) == 0 && anchor[0] == '\0')
        return;
    if (!show(page, anchor, 0, NAV_NEW)) {   // put the selection back
        ui_tree_node *old = strcmp(app.cur, HELP_INDEX) == 0 ? ui_tree_child(app.tree, NULL, 0) : find_in(NULL, app.cur);
        ui_tree_select(app.tree, old);
    }
}

static void layout(int w, int h)
{
    app.win_w = w;
    app.win_h = h;
    int tw = app.tree_shown ? w / 3 : 0;   // the page takes the whole window with the tree hidden
    int x = app.tree_shown ? tw + 4 : 0;
    ui_widget_move(app.tree, 0, 0, tw, h);
    ui_widget_move(app.md, x, 0, w - x, h);
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    switch (*(int *)arg) {
    case M_BACK:
        go_history(app.back, &app.nback, NAV_BACK);
        break;
    case M_FORWARD:
        go_history(app.fwd, &app.nfwd, NAV_FORWARD);
        break;
    case M_CONTENTS:
        if (strcmp(app.cur, HELP_INDEX) != 0)
            show(HELP_INDEX, NULL, 0, NAV_NEW);
        break;
    case M_TREE:
        app.tree_shown = !app.tree_shown;
        ui_widget_show(app.tree, app.tree_shown);
        if (!app.tree_shown)
            ui_widget_focus(app.md);   // the hidden tree must not keep the keys
        layout(app.win_w, app.win_h);
        send_menu();
        break;
    case M_THEME: {
        ui_text_theme t;
        if (ui_theme_dialog_run(app.win, "help", "light", &t) == UI_ID_OK)
            ui_view_set_theme(app.md, &t);
        break;
    }
    case M_CLOSE:
        ui_quit();
        break;
    case M_COPY:
        ui_widget_edit(app.md, UI_EDIT_COPY);    // 0 with nothing selected: harmless
        break;
    case M_SELALL:
        ui_widget_edit(app.md, UI_EDIT_SELECT_ALL);
        break;
    }
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: help [page]\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "help: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.tree_shown = true;
    app.win = ui_window_new("Help", WIN_W, WIN_H, UI_RESIZABLE);
    app.tree = app.win != NULL ? ui_tree_new(app.win, 0, 0, WIN_W / 3, WIN_H) : NULL;
    app.md = app.tree != NULL ? ui_view_new(app.win, WIN_W / 3 + 4, 0, WIN_W - WIN_W / 3 - 4, WIN_H, 0) : NULL;
    if (app.md == NULL) {
        fprintf(stderr, "help: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }

    ui_text_theme theme;
    ui_theme_for("help", "light", &theme);
    ui_view_set_theme(app.md, &theme);

    size_t len = 0;
    char *readme = file_read_all(HELP_ROOT "/" HELP_INDEX, 0, &len);
    if (readme == NULL) {
        say(UI_MB_ERROR, "Can't read " HELP_ROOT "/" HELP_INDEX ": %s%s", strerror(errno), "");
        ui_exit();
        return 1;
    }
    app.nodes = help_tree_parse(readme, len);
    int perr = errno;
    free(readme);
    if (app.nodes == NULL) {
        say(UI_MB_ERROR, "Can't read the contents of " HELP_INDEX ": %s%s", strerror(perr), "");
        ui_exit();
        return 1;
    }
    app.contents = (help_node){ "Contents", HELP_INDEX, NULL, NULL };
    ui_tree_add(app.tree, NULL, app.contents.text, (intptr_t)&app.contents);
    add_nodes(NULL, app.nodes);
    int top = ui_tree_child_count(app.tree, NULL);
    for (int i = 1; i < top; i++)
        ui_tree_expand(app.tree, ui_tree_child(app.tree, NULL, i), true);

    ui_on(app.md, UI_LINK, on_link, NULL);
    ui_on(app.tree, UI_CHANGED, on_tree, NULL);
    ui_on(app.tree, UI_ACTIVATE, on_tree, NULL);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    layout(WIN_W, WIN_H);
    send_menu();

    bool ok = false;
    if (argc == 2) {
        char page[ACE_PATH_SIZE];
        snprintf(page, sizeof page, "%s", argv[1]);
        const char *anchor = split_anchor(page);
        ok = show(page, anchor, 0, NAV_NEW);
    }
    if (!ok)
        show(HELP_INDEX, NULL, 0, NAV_NEW);
    ui_widget_focus(app.md);
    ui_run();
    ui_exit();
    help_tree_free(app.nodes);
    return 0;
}
