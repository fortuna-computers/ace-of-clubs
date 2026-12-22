// usenet_sub: see usenet_sub.h.
#include "usenet_sub.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "grouplist.h"

#define DLG_W 460
#define DLG_H 360

// A filter that leaves no more than this many groups opens every branch.
#define OPEN_ALL_MAX 100

typedef struct {                        // what a tree node stands for (its data is the index)
    const char *name;                   // in the list's buffer, `len` bytes
    size_t len, below;
    bool group;
} node_t;

static struct {
    ui_window *dlg;
    ui_widget *field, *filter_btn, *tree, *toggle, *refresh, *status;
    newsrc_t *nr;
    const char *server, *path;
    glist_t list;
    bool have_list, downloading, changed, oom;
    char filter[GLIST_NAME_MAX];
    node_t *nodes;
    size_t nnodes, cap;
    char major[GLIST_MAJOR_MAX][GLIST_NAME_MAX];
    int nmajor;
    int timer;
} d;

static const node_t *node_of(ui_tree_node *n)
{
    if (n == NULL)
        return NULL;
    intptr_t i = ui_tree_data(d.tree, n);
    return i >= 0 && (size_t)i < d.nnodes ? &d.nodes[i] : NULL;
}

static void node_name(char *out, const node_t *nd)
{
    snprintf(out, GLIST_NAME_MAX, "%.*s", (int)nd->len, nd->name);
}

static bool is_subscribed(const char *name)
{
    const nr_group_t *g = newsrc_find(d.nr, name);
    return g != NULL && g->subscribed;
}

static void node_text(char *out, size_t n, const node_t *nd)
{
    char name[GLIST_NAME_MAX], count[32] = "";
    node_name(name, nd);
    if (nd->below != 0)
        snprintf(count, sizeof count, " (%zu)", nd->below);
    snprintf(out, n, "%s%s%s", nd->group && is_subscribed(name) ? "* " : "", name, count);
}

static int add_node(const glist_child_t *c, void *arg)
{
    if (d.nnodes == d.cap) {
        size_t cap = d.cap != 0 ? d.cap * 2 : 128;
        node_t *nodes = realloc(d.nodes, cap * sizeof *nodes);
        if (nodes == NULL) {
            d.oom = true;
            return 1;
        }
        d.nodes = nodes;
        d.cap = cap;
    }
    node_t *nd = &d.nodes[d.nnodes];
    *nd = (node_t){ .name = c->name, .len = c->len, .below = c->below, .group = c->group };
    char text[GLIST_NAME_MAX + 40];
    node_text(text, sizeof text, nd);
    errno = 0;
    ui_tree_node *n = ui_tree_add(d.tree, arg, text, (intptr_t)d.nnodes);
    if (n == NULL) {                    // a name that is not UTF-8 is left out
        d.oom = errno == ENOMEM;
        return d.oom ? 1 : 0;
    }
    d.nnodes++;
    if (c->below != 0)
        ui_tree_set_expandable(d.tree, n, true);
    return 0;
}

static void check_oom(void)
{
    if (d.oom)
        ui_widget_set_text(d.status, "Out of memory: not every group is shown.");
}

static void add_children(ui_tree_node *parent, const char *prefix, size_t plen)
{
    glist_children(&d.list, prefix, plen, d.filter, add_node, parent);
    check_oom();
}

typedef struct {
    glist_child_t *c;
    size_t n, cap;
} children_t;

static int collect(const glist_child_t *c, void *arg)
{
    children_t *k = arg;
    if (k->n == k->cap) {
        size_t cap = k->cap != 0 ? k->cap * 2 : 128;
        glist_child_t *grown = realloc(k->c, cap * sizeof *grown);
        if (grown == NULL) {
            d.oom = true;
            return 1;
        }
        k->c = grown;
        k->cap = cap;
    }
    k->c[k->n++] = *c;
    return 0;
}

// The top level: the major hierarchies, a separator row, the others (17.20f).
static void add_top(void)
{
    children_t k = { 0 };
    glist_children(&d.list, "", 0, d.filter, collect, &k);
    size_t major = glist_order_major(k.c, k.n, d.major, d.nmajor);
    for (size_t i = 0; i < k.n; i++) {
        // Data -1: node_of gives NULL, so the row cannot be subscribed or opened.
        if (i == major && major != 0 && ui_tree_add(d.tree, NULL, "----------", -1) == NULL) {
            d.oom = true;
            break;
        }
        if (add_node(&k.c[i], NULL) != 0)
            break;
    }
    free(k.c);
    check_oom();
}

static void on_expand(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)user;
    const node_t *nd = node_of(arg);
    if (nd != NULL) {
        const char *name = nd->name;    // d.nodes may move while the children are added
        add_children(arg, name, nd->len);
    }
}

static void open_all(ui_tree_node *parent)
{
    for (int i = 0; i < ui_tree_child_count(d.tree, parent); i++) {
        ui_tree_node *n = ui_tree_child(d.tree, parent, i);
        const node_t *nd = node_of(n);
        if (nd != NULL && nd->below != 0 && !d.oom) {
            ui_tree_expand(d.tree, n, true);
            open_all(n);
        }
    }
}

static void update_toggle(void)
{
    const node_t *nd = node_of(ui_tree_selected(d.tree));
    char name[GLIST_NAME_MAX] = "";
    if (nd != NULL && nd->group)
        node_name(name, nd);
    ui_widget_enable(d.toggle, name[0] != '\0');
    ui_widget_set_text(d.toggle, name[0] != '\0' && is_subscribed(name) ? "Unsubscribe" : "Subscribe");
}

// The tree from the top, for the list and the filter at hand, and how many groups it has.
static void fill_tree(void)
{
    ui_tree_remove_children(d.tree, NULL);
    d.nnodes = 0;
    d.oom = false;
    if (d.have_list) {
        size_t n = glist_count(&d.list, d.filter);
        char text[80];
        if (n == 0)
            snprintf(text, sizeof text, "No group matches.");
        else
            snprintf(text, sizeof text, "%zu group%s.", n, n == 1 ? "" : "s");
        ui_widget_set_text(d.status, text);
        add_top();
        if (d.filter[0] != '\0' && n <= OPEN_ALL_MAX)
            open_all(NULL);
    }
    update_toggle();
}

static void set_downloading(bool on)
{
    d.downloading = on;
    ui_widget_enable(d.refresh, !on);
}

static void on_progress(int id, void *user)
{
    (void)id; (void)user;
    long n = net_list_progress();
    if (!d.downloading || n < 0)
        return;
    char text[80];
    snprintf(text, sizeof text, "Downloading the group list: %ld groups...", n);
    ui_widget_set_text(d.status, text);
}

static void download(void)
{
    net_job_t j = { .kind = NJ_LIST };
    snprintf(j.path, sizeof j.path, "%s", d.path);
    if (net_submit(&j) < 0) {
        ui_widget_set_text(d.status, "The network thread is busy: try Refresh in a moment.");
        return;
    }
    set_downloading(true);
    ui_widget_set_text(d.status, "Downloading the group list...");
}

void usenet_sub_list_done(net_result_t *r)
{
    if (d.dlg == NULL || !d.downloading)
        return;                         // the network thread saved it: the next opening reads it
    set_downloading(false);
    if (r->list == NULL) {
        char text[300];
        snprintf(text, sizeof text, "Failed: %s", r->msg);
        ui_widget_set_text(d.status, text);
        return;
    }
    if (strcmp(r->list->server, d.server) != 0) {   // one begun before the server was changed
        download();
        return;
    }
    ui_tree_remove_children(d.tree, NULL);          // its nodes point into the old list
    d.nnodes = 0;
    glist_free(&d.list);
    d.list = *r->list;
    memset(r->list, 0, sizeof *r->list);
    d.have_list = true;
    fill_tree();
    if (r->msg[0] != '\0')
        ui_widget_set_text(d.status, r->msg);       // it could not be saved
}

static void toggle_selected(void)
{
    ui_tree_node *n = ui_tree_selected(d.tree);
    const node_t *nd = node_of(n);
    if (nd == NULL || !nd->group)
        return;
    char name[GLIST_NAME_MAX];
    node_name(name, nd);
    if (is_subscribed(name)) {
        newsrc_unsubscribe(d.nr, name);
    } else if (newsrc_subscribe(d.nr, name) == NULL) {
        ui_widget_set_text(d.status, "Out of memory.");
        return;
    }
    d.changed = true;
    char text[GLIST_NAME_MAX + 40];
    node_text(text, sizeof text, nd);
    ui_tree_set_text(d.tree, n, text);
    update_toggle();
}

static void on_toggle(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    toggle_selected();
}

// Enter or a double-click: on a branch the tree opens it, on a group with nothing under it
// this subscribes.
static void on_activate(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    const node_t *nd = node_of(ui_tree_selected(d.tree));
    if (nd != NULL && nd->below == 0)
        toggle_selected();
}

static void on_select(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    update_toggle();
}

static void on_filter(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    snprintf(d.filter, sizeof d.filter, "%s", ui_widget_text(d.field));
    fill_tree();
}

static void on_refresh(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    if (!d.downloading)
        download();
}

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)event; (void)arg; (void)user;
    ui_dialog_end(d.dlg, UI_ID_OK);
}

// The saved list when it is this server's, else a download (or the one already running).
static void first_list(void)
{
    if (glist_load(&d.list, d.path) == 0) {
        if (strcmp(d.list.server, d.server) == 0)
            d.have_list = true;
        else
            glist_free(&d.list);
    } else if (errno != ENOENT) {
        fprintf(stderr, "usenet: can't read %s: %s\n", d.path, strerror(errno));
    }
    if (net_list_progress() >= 0) {
        set_downloading(true);
        fill_tree();
        ui_widget_set_text(d.status, "Downloading the group list...");
    } else if (d.have_list) {
        fill_tree();
    } else {
        download();
    }
}

bool usenet_sub_run(ui_window *owner, newsrc_t *nr, const char *server, const char *path,
                    const char *major)
{
    memset(&d, 0, sizeof d);
    d.nr = nr;
    d.server = server;
    d.path = path;
    d.nmajor = glist_parse_major(major, d.major, GLIST_MAJOR_MAX);
    d.dlg = ui_dialog_new(owner, "Subscribe", DLG_W, DLG_H, 0);
    if (d.dlg == NULL)
        return false;
    ui_label_new(d.dlg, 8, 12, 60, 16, "Filter:");
    d.field = ui_field_new(d.dlg, 70, 8, DLG_W - 70 - 96, 0);
    d.filter_btn = ui_button_new(d.dlg, DLG_W - 88, 7, 80, 26, "Filter");
    d.tree = ui_tree_new(d.dlg, 8, 40, DLG_W - 16, DLG_H - 40 - 74);
    d.status = ui_label_new(d.dlg, 8, DLG_H - 68, DLG_W - 16, 16, "");
    d.toggle = ui_button_new(d.dlg, 8, DLG_H - 36, 110, 26, "Subscribe");
    d.refresh = ui_button_new(d.dlg, 126, DLG_H - 36, 90, 26, "Refresh");
    ui_widget *close = ui_button_new(d.dlg, DLG_W - 88, DLG_H - 36, 80, 26, "Close");
    if (d.field == NULL || d.filter_btn == NULL || d.tree == NULL || d.status == NULL || d.toggle == NULL
        || d.refresh == NULL || close == NULL) {
        ui_widget_destroy(d.dlg);
        memset(&d, 0, sizeof d);
        return false;
    }
    ui_field_set_max_length(d.field, GLIST_NAME_MAX - 1);
    ui_widget_enable(d.toggle, false);
    ui_on(d.filter_btn, UI_CLICKED, on_filter, NULL);
    ui_on(d.toggle, UI_CLICKED, on_toggle, NULL);
    ui_on(d.refresh, UI_CLICKED, on_refresh, NULL);
    ui_on(d.tree, UI_CHANGED, on_select, NULL);
    ui_on(d.tree, UI_EXPAND, on_expand, NULL);
    ui_on(d.tree, UI_ACTIVATE, on_activate, NULL);
    ui_on(close, UI_CLICKED, on_close, NULL);
    ui_window_set_default(d.dlg, d.filter_btn);
    ui_window_set_cancel(d.dlg, close);
    ui_widget_focus(d.field);
    d.timer = ui_timer(500, true, on_progress, NULL);
    first_list();
    ui_dialog_run(d.dlg);
    bool changed = d.changed;
    ui_timer_cancel(d.timer);
    glist_free(&d.list);
    free(d.nodes);
    memset(&d, 0, sizeof d);
    return changed;
}
