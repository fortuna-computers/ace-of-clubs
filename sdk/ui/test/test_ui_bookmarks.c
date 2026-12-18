// Host tests for the Organize Bookmarks dialog (ui_bookmarks.h, task 17.2e1) against the fake
// window manager: scripted timers press its buttons and answer the boxes it opens.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_bookmarks.h"
#include "ui_internal.h"

static char root[64];

// The dialog's children, in creation order.
enum { LIST, OPEN, RENAME, UP, DOWN, DELETE, CLOSE };

// B n: press button n of the top dialog; K hid: a key in it; M id: end the top dialog (a box)
// with id; I text: type text into the top input box and end it with OK; D n / E n: button n
// must be disabled / enabled.
typedef struct { char kind; int n; const char *text; } step;
static step script[10];
static int nscript, nrun;

static ui_window *top_dialog(void)
{
    ui_window *box = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying)
            box = r;
    }
    return box;
}

static ui_widget *child(ui_window *dlg, int n)
{
    ui_widget *c = dlg->first;
    while (n-- > 0)
        c = c->next;
    return c;
}

static void run_step(int id, void *user)
{
    (void)id, (void)user;
    ui_window *box = top_dialog();
    assert(box != NULL && nrun < nscript);
    step s = script[nrun++];
    if (nrun < nscript)   // before the action: it may open a box that runs the next steps
        ui_timer(10, false, run_step, NULL);
    int w = ui_window_id(box);
    switch (s.kind) {
    case 'B': {
        int x, y, bw, bh;
        ui_widget_rect(child(box, s.n), &x, &y, &bw, &bh);
        fake_press(w, UI_BUTTON_LEFT, x + bw / 2, y + bh / 2, true);
        fake_press(w, UI_BUTTON_LEFT, x + bw / 2, y + bh / 2, false);
        assert(ui_dispatch() == 0);
        break;
    }
    case 'K':
        fake_key(w, s.n, 0, 0, true);
        fake_key(w, s.n, 0, 0, false);
        assert(ui_dispatch() == 0);
        break;
    case 'M':
        assert(ui_dialog_end(box, s.n) == 0);
        break;
    case 'I':
        ui_widget_set_text(ui__box_tag_field(box), s.text);
        assert(ui_dialog_end(box, UI_ID_OK) == 0);
        break;
    case 'D':
        assert(!ui_widget_enabled(child(box, s.n)));
        break;
    case 'E':
        assert(ui_widget_enabled(child(box, s.n)));
        break;
    }
}

#define SCRIPT(...) do { \
        step st_[] = { __VA_ARGS__ }; \
        nscript = (int)(sizeof st_ / sizeof st_[0]); \
        memcpy(script, st_, sizeof st_); \
        nrun = 0; \
        ui_timer(10, false, run_step, NULL); \
    } while (0)

#define KEY_DOWN 0x51

static char *slurp(const char *path)
{
    static char buf[512];
    FILE *f = fopen(path, "r");
    assert(f != NULL);
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static char path[128];
static ui_window *owner;

static bm_list *fresh(void)
{
    bm_list *l = bm_new();
    assert(bm_add(l, "ftp://a/", "Alpha") == 0 && bm_add(l, "ftp://b/", "Beta") == 0 &&
           bm_add(l, "ftp://c/", "") == 0);
    assert(bm_save(l, path) == 0);
    return l;
}

static void test_pick(void)
{
    bm_list *l = fresh();
    SCRIPT({ 'D', UP }, { 'E', DOWN }, { 'K', KEY_DOWN }, { 'E', UP }, { 'B', OPEN });
    assert(ui_bookmarks_run(owner, NULL, l, path) == 1);
    assert(nrun == nscript);

    SCRIPT({ 'B', CLOSE });
    assert(ui_bookmarks_run(owner, "Title", l, path) == -1);

    // A double click on a row, and Enter, pick it.
    SCRIPT({ 'K', KEY_DOWN }, { 'K', KEY_DOWN }, { 'D', DOWN }, { 'K', 0x28 });
    assert(ui_bookmarks_run(owner, NULL, l, path) == 2);
    bm_free(l);

    bm_list *empty = bm_new();   // no rows: Open, Rename, Delete are dim
    SCRIPT({ 'D', OPEN }, { 'D', RENAME }, { 'D', DELETE }, { 'D', UP }, { 'D', DOWN }, { 'B', CLOSE });
    assert(ui_bookmarks_run(owner, NULL, empty, path) == -1);
    bm_free(empty);
    fake_clear();
}

static void test_delete(void)
{
    bm_list *l = fresh();
    SCRIPT({ 'K', KEY_DOWN }, { 'B', DELETE }, { 'M', UI_ID_NO }, { 'B', CLOSE });
    assert(ui_bookmarks_run(owner, NULL, l, path) == -1);
    assert(nrun == nscript && bm_count(l) == 3);

    SCRIPT({ 'K', KEY_DOWN }, { 'B', DELETE }, { 'M', UI_ID_YES }, { 'B', CLOSE });
    assert(ui_bookmarks_run(owner, NULL, l, path) == -1);
    assert(nrun == nscript && bm_count(l) == 2);
    assert(strcmp(slurp(path), "ftp://a/\tAlpha\nftp://c/\t\n") == 0);
    bm_free(l);
}

static void test_rename_move(void)
{
    bm_list *l = fresh();
    SCRIPT({ 'B', RENAME }, { 'I', 0, "Home" }, { 'B', DOWN }, { 'E', UP }, { 'E', DOWN }, { 'B', DOWN }, { 'E', UP }, { 'D', DOWN }, { 'B', CLOSE });
    // Row 0 renamed, then moved down twice: it stays selected, so Move Down goes dim at the end.
    assert(ui_bookmarks_run(owner, NULL, l, path) == -1);
    assert(strcmp(slurp(path), "ftp://b/\tBeta\nftp://c/\t\nftp://a/\tHome\n") == 0);

    SCRIPT({ 'B', RENAME }, { 'M', UI_ID_CANCEL }, { 'B', CLOSE });   // cancel changes nothing
    assert(ui_bookmarks_run(owner, NULL, l, path) == -1);
    assert(strcmp(bm_title(l, 0), "Beta") == 0);
    bm_free(l);
}

static void test_save_error(void)
{
    char bad[160];
    snprintf(bad, sizeof bad, "%s/no/such/dir/bm", root);
    bm_list *l = fresh();
    SCRIPT({ 'B', DOWN }, { 'M', UI_ID_OK }, { 'B', CLOSE });   // the error box, then Close
    assert(ui_bookmarks_run(owner, NULL, l, bad) == -1);
    assert(nrun == nscript);
    assert(strcmp(bm_url(l, 0), "ftp://b/") == 0);   // the change stays in memory
    assert(strcmp(slurp(path), "ftp://a/\tAlpha\nftp://b/\tBeta\nftp://c/\t\n") == 0);
    bm_free(l);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/uibm.XXXXXX");
    assert(mkdtemp(root) != NULL);
    snprintf(path, sizeof path, "%s/bm", root);
    fake_reset();
    assert(ui_init() == 0);
    owner = ui_window_new("Test", 300, 200, 0);
    assert(owner != NULL && ui_dispatch() == 0);
    test_pick();
    test_delete();
    test_rename_move();
    test_save_error();
    ui_exit();
    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
    printf("all passed\n");
    return 0;
}
