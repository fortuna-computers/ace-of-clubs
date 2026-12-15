// Host tests for the file document (ui_doc.h, task 16.26c) against the fake window
// manager: the modal boxes and the file dialog are answered by scripted timers.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_doc.h"
#include "ui_internal.h"

static char root[64];
static ui_window *win;
static ui_doc doc;

// What the "app" does: the content is a string; load/save record their calls.
static char content[64];
static int loads, saves;
static int load_errno, save_errno;       // 0: succeed
static char load_msg[64];

static int do_load(void *user, const char *path, char *err, size_t errlen)
{
    (void)user, (void)path;
    loads++;
    if (load_errno != 0) {
        content[0] = '\0';
        snprintf(err, errlen, "%s", load_msg);
        errno = load_errno;
        return -1;
    }
    strcpy(content, "loaded");
    return 0;
}

static int do_save(void *user, const char *path, char *err, size_t errlen)
{
    (void)user, (void)err, (void)errlen;
    saves++;
    if (save_errno != 0) {
        errno = save_errno;
        return -1;
    }
    FILE *f = fopen(path, "w");
    if (f == NULL)
        return -1;
    fputs(content, f);
    fclose(f);
    return 0;
}

// ---- The scripted answers --------------------------------------------------------

typedef struct { char kind; int id; const char *text; } step;   // 'M' end the box with id; 'F' type text in the file dialog
static step script[8];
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

static void run_step(int id, void *user)
{
    (void)id, (void)user;
    ui_window *box = top_dialog();
    assert(box != NULL && nrun < nscript);
    step s = script[nrun++];
    if (s.kind == 'M') {
        assert(ui_dialog_end(box, s.id) == 0);
    } else {
        ui_widget *f = box->first;
        for (int i = 0; i < 5; i++)
            f = f->next;   // the file dialog's field
        ui_widget_set_text(f, s.text);
        ui_widget_focus(f);
        int w = ui_window_id(box);
        fake_key(w, 0x28, 0, 0, true);
        fake_key(w, 0x28, 0, 0, false);
        assert(ui_dispatch() == 0);
    }
    if (nrun < nscript)
        ui_timer(10, false, run_step, NULL);
}

// Arms the answers for the next blocking calls, in order.
static void answers(const step *s, int n)
{
    memcpy(script, s, (size_t)n * sizeof *s);
    nscript = n;
    nrun = 0;
    ui_timer(10, false, run_step, NULL);
}

static void done(void)
{
    assert(nrun == nscript);   // every scripted box appeared
    nscript = nrun = 0;
}

static void reset(void)
{
    fake_clear();
    loads = saves = load_errno = save_errno = 0;
    load_msg[0] = '\0';
}

static const char *path_of(const char *rel)
{
    static char b[300];
    snprintf(b, sizeof b, "%s/%s", root, rel);
    return b;
}

// ---- Tests --------------------------------------------------------------------------

static void test_name_title(void)
{
    assert(strcmp(ui_doc_name(&doc), "Untitled") == 0);
    ui_doc_set_path(&doc, path_of("a.txt"));
    assert(strcmp(ui_doc_name(&doc), "a.txt") == 0 && !doc.modified);
    assert(fake_count("title") >= 1 && fake_count("\"a.txt - Test\"") == 1);
    fake_clear();
    ui_doc_set_modified(&doc, true);
    assert(doc.modified && fake_count("\"*a.txt - Test\"") == 1);
    fake_clear();
    ui_doc_set_modified(&doc, true);   // no change: no new title
    assert(fake_count("title") == 0);
    ui_doc_set_path(&doc, "");
    assert(!doc.modified && strcmp(ui_doc_name(&doc), "Untitled") == 0);
    assert(fake_count("\"Untitled - Test\"") == 1);
}

static void test_confirm(void)
{
    reset();
    assert(ui_doc_confirm_discard(&doc));   // unmodified: no box
    ui_doc_set_path(&doc, path_of("c.txt"));
    ui_doc_set_modified(&doc, true);
    strcpy(content, "text");

    answers((step[]){ { 'M', UI_ID_YES, NULL } }, 1);   // Yes: saves to the path
    assert(ui_doc_confirm_discard(&doc));
    done();
    assert(saves == 1 && !doc.modified);

    ui_doc_set_modified(&doc, true);
    answers((step[]){ { 'M', UI_ID_NO, NULL } }, 1);
    assert(ui_doc_confirm_discard(&doc));
    done();
    assert(saves == 1 && doc.modified);   // not saved, flag untouched

    answers((step[]){ { 'M', UI_ID_CANCEL, NULL } }, 1);
    assert(!ui_doc_confirm_discard(&doc));
    done();
    assert(saves == 1);

    save_errno = EACCES;   // Yes, but the save fails (its error box answered)
    answers((step[]){ { 'M', UI_ID_YES, NULL }, { 'M', UI_ID_OK, NULL } }, 2);
    assert(!ui_doc_confirm_discard(&doc));
    done();
    assert(doc.modified && strcmp(doc.path, path_of("c.txt")) == 0);
}

static void test_save(void)
{
    reset();
    ui_doc_set_path(&doc, "");
    strcpy(content, "hello");
    ui_doc_set_modified(&doc, true);

    answers((step[]){ { 'M', UI_ID_CANCEL, NULL } }, 1);   // Untitled: Save As, cancelled
    assert(!ui_doc_save(&doc));
    done();
    assert(saves == 0 && doc.path[0] == '\0' && doc.modified);

    answers((step[]){ { 'F', 0, path_of("new.txt") } }, 1);
    assert(ui_doc_save(&doc));
    done();
    assert(saves == 1 && strcmp(doc.path, path_of("new.txt")) == 0 && !doc.modified);
    FILE *f = fopen(path_of("new.txt"), "r");
    char buf[16] = "";
    assert(f != NULL && fgets(buf, sizeof buf, f) != NULL && strcmp(buf, "hello") == 0);
    fclose(f);

    ui_doc_set_modified(&doc, true);
    assert(ui_doc_save(&doc) && saves == 2 && !doc.modified);   // has a path: no dialog

    // Save As that fails: path and flag as they were, an error box shown.
    ui_doc_set_modified(&doc, true);
    save_errno = EIO;
    answers((step[]){ { 'F', 0, path_of("other.txt") }, { 'M', UI_ID_OK, NULL } }, 2);
    assert(!ui_doc_save_as(&doc));
    done();
    assert(strcmp(doc.path, path_of("new.txt")) == 0 && doc.modified);
    assert(fake_count("Input/output") >= 1);
}

static void test_open(void)
{
    reset();
    ui_doc_set_path(&doc, "");
    strcpy(content, "");

    assert(ui_doc_open(&doc, path_of("x.txt")));
    assert(loads == 1 && strcmp(content, "loaded") == 0 && !doc.modified);
    assert(strcmp(doc.path, path_of("x.txt")) == 0);

    // A missing file is a new document under that name.
    load_errno = ENOENT;
    assert(ui_doc_open(&doc, path_of("missing.txt")));
    assert(strcmp(doc.path, path_of("missing.txt")) == 0 && !doc.modified && content[0] == '\0');

    // Another error: a box with the callback's message, then an Untitled document.
    load_errno = EACCES;
    snprintf(load_msg, sizeof load_msg, "no way in");
    answers((step[]){ { 'M', UI_ID_OK, NULL } }, 1);
    assert(!ui_doc_open(&doc, path_of("locked.txt")));
    done();
    assert(doc.path[0] == '\0' && !doc.modified);
    assert(fake_count("no way in") == 1);

    // Without a message: strerror.
    load_msg[0] = '\0';
    answers((step[]){ { 'M', UI_ID_OK, NULL } }, 1);
    assert(!ui_doc_open(&doc, path_of("locked.txt")));
    done();
    assert(fake_count("Permission") >= 1);

    // Asked: the Open dialog; cancelled changes nothing.
    load_errno = 0;
    ui_doc_set_path(&doc, path_of("keep.txt"));
    int before = loads;
    answers((step[]){ { 'M', UI_ID_CANCEL, NULL } }, 1);
    assert(!ui_doc_open(&doc, NULL));
    done();
    assert(loads == before && strcmp(doc.path, path_of("keep.txt")) == 0);

    answers((step[]){ { 'F', 0, path_of("new.txt") } }, 1);
    assert(ui_doc_open(&doc, NULL));
    done();
    assert(loads == before + 1 && strcmp(doc.path, path_of("new.txt")) == 0);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/uidoc.XXXXXX");
    assert(mkdtemp(root) != NULL);
    fake_reset();
    assert(ui_init() == 0);
    win = ui_window_new("Test", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    ui_doc_init(&doc, win, "Test", "Text|*.txt|All files|*", do_load, do_save, NULL);
    test_name_title();
    test_confirm();
    test_save();
    test_open();
    ui_exit();
    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
    printf("all passed\n");
    return 0;
}
