// files_job.c: see files_job.h.
#include "files_job.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "files_path.h"

#define STEPS_PER_TICK 16
#define SHOW_AFTER_MS 500
#define BAR_MAX 1000

static struct {
    fj_job *j;
    fj_kind kind;
    ui_window *owner, *dlg;
    ui_widget *label, *bar;
    int timer, show_timer;
    bool want_dlg;            // 500 ms passed: show the dialog at the next step
    bool busy_bar;
    char shown[FP_PATH_MAX + 16];  // the file name the label shows
    fjob_done_cb done;
    void *user;
} g = { .timer = -1, .show_timer = -1 };

const char *fjob_verb(void)
{
    switch (g.kind) {
    case FJ_COPY: return "Copying";
    case FJ_DELETE: return "Deleting";
    default: return "Moving";
    }
}

bool fjob_busy(void)
{
    return g.j != NULL;
}

static const char *base(const char *path)
{
    const char *s = strrchr(path, '/');
    return s != NULL && s[1] != '\0' ? s + 1 : path;
}

static void tick(int id, void *user);

// Start the timer that drives the next step; false when the loop has no timer left.
static bool arm_timer(void)
{
    g.timer = ui_timer(0, false, tick, NULL);
    return g.timer >= 0;
}

static void release(void);

// Like arm_timer, but a job nothing can drive ends as failed (it would stay busy forever).
static void arm(void)
{
    if (arm_timer())
        return;
    int err = errno != 0 ? errno : ENOMEM;
    fprintf(stderr, "files: can't start the job timer: %s\n", strerror(err));
    fjob_done_cb done = g.done;
    void *u = g.user;
    release();
    if (done != NULL)
        done(FJ_FAILED, err, "", u);
}

// ---- The progress dialog -----------------------------------------------------------------

static void on_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    if (g.j != NULL)
        fj_cancel(g.j);
}

// Esc and the close box end the dialog: stop the job. Our own ui_dialog_end
// has already cleared g.dlg.
static void on_dialog_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    if (w != g.dlg)
        return;
    g.dlg = NULL;
    if (g.j != NULL && *(int *)arg == UI_ID_CANCEL)
        fj_cancel(g.j);
}

static void build_dialog(void)
{
    int fh = ui_font_height(g.owner), w = 320, h = 8 + fh + 8 + 16 + 10 + 24 + 8;
    g.dlg = ui_dialog_new(g.owner, "File Manager", w, h, 0);
    if (g.dlg == NULL)
        return;
    g.shown[0] = '\0';
    g.label = ui_label_new(g.dlg, 10, 8, w - 20, fh + 2, "");
    g.bar = ui_progress_new(g.dlg, 10, 8 + fh + 8, w - 20, 16);
    ui_widget *cancel = ui_button_new(g.dlg, (w - 90) / 2, 8 + fh + 8 + 16 + 10, 90, 24, "Cancel");
    if (g.label == NULL || g.bar == NULL || cancel == NULL) {
        ui_dialog_end(g.dlg, UI_ID_OK);
        g.dlg = NULL;
        return;
    }
    ui_progress_set_range(g.bar, 0, BAR_MAX);
    g.busy_bar = false;
    ui_on(g.dlg, UI_DIALOG_DONE, on_dialog_done, NULL);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
}

static void update_dialog(void)
{
    long long done, total;
    const char *cur;
    fj_progress(g.j, &done, &total, &cur);
    if (total <= 0) {
        if (!g.busy_bar) {
            ui_progress_set_busy(g.bar, true);
            g.busy_bar = true;
        }
    } else {
        if (g.busy_bar) {
            ui_progress_set_busy(g.bar, false);
            g.busy_bar = false;
        }
        ui_progress_set(g.bar, (int)(done * BAR_MAX / total));
    }
    char text[FP_PATH_MAX + 16];
    snprintf(text, sizeof text, "%s %s", fjob_verb(), cur != NULL ? base(cur) : "...");
    if (strcmp(text, g.shown) != 0) {
        ui_widget_set_text(g.label, text);
        snprintf(g.shown, sizeof g.shown, "%s", text);
    }
}

static void show_timer_cb(int id, void *user)
{
    (void)id;
    (void)user;
    g.show_timer = -1;
    g.want_dlg = true;
}

// ---- Name clashes ------------------------------------------------------------------------------

static void on_answer(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    if (g.j == NULL)
        return;
    switch (*(int *)arg) {
    case UI_ID_YES: fj_answer(g.j, FJ_REPLACE); break;
    case UI_ID_NO: fj_answer(g.j, FJ_SKIP); break;
    default: fj_answer(g.j, FJ_STOP); break;
    }
    arm();
}

static void ask(void)
{
    const char *clash = fj_clash(g.j);
    char dir[FP_PATH_MAX] = "/", text[2 * FP_PATH_MAX + 64];
    if (clash == NULL)
        clash = "?";
    const char *name = base(clash);
    if (name > clash + 1)
        snprintf(dir, sizeof dir, "%.*s", (int)(name - clash - 1), clash);
    snprintf(text, sizeof text, "'%s' already exists in %s.\nReplace it?", name, dir);
    ui_window *parent = g.dlg != NULL ? g.dlg : g.owner;
    if (ui_message_box(parent, "File Manager", text,
                       UI_MB_YES_NO_CANCEL | UI_MB_QUESTION, on_answer, NULL) == NULL) {
        fj_answer(g.j, FJ_STOP);
        arm();
    }
}

// ---- The job -------------------------------------------------------------------------------------

static void release(void)
{
    ui_timer_cancel(g.timer);
    ui_timer_cancel(g.show_timer);
    g.timer = g.show_timer = -1;
    if (g.dlg != NULL) {
        ui_window *d = g.dlg;
        g.dlg = NULL;
        ui_dialog_end(d, UI_ID_OK);
    }
    fj_free(g.j);
    g.j = NULL;
    g.want_dlg = false;
}

static void tick(int id, void *user)
{
    (void)id;
    (void)user;
    g.timer = -1;
    if (g.j == NULL)
        return;
    fj_state st = FJ_MORE;
    for (int i = 0; i < STEPS_PER_TICK && st == FJ_MORE; i++)
        st = fj_step(g.j);
    if (st == FJ_ASK) {
        ask();
        return;
    }
    if (st == FJ_MORE) {
        if (g.want_dlg && g.dlg == NULL) {
            g.want_dlg = false;
            build_dialog();
        }
        if (g.dlg != NULL)
            update_dialog();
        arm();
        return;
    }
    char path[FP_PATH_MAX] = "";
    const char *failed = NULL;
    int err = st == FJ_FAILED ? fj_error(g.j, &failed) : 0;
    if (failed != NULL)
        snprintf(path, sizeof path, "%s", failed);
    fjob_done_cb done = g.done;
    void *u = g.user;
    release();
    if (done != NULL)
        done(st, err, path, u);
}

int fjob_start(ui_window *owner, fj_kind kind, const char *const *srcs, int n, const char *dest,
               fjob_done_cb done, void *user)
{
    if (g.j != NULL) {
        errno = EBUSY;
        return -1;
    }
    g.j = fj_new(kind, srcs, n, dest);
    if (g.j == NULL)
        return -1;
    g.kind = kind;
    g.owner = owner;
    g.done = done;
    g.user = user;
    g.want_dlg = false;
    g.show_timer = ui_timer(SHOW_AFTER_MS, false, show_timer_cb, NULL);
    if (!arm_timer()) {
        int err = errno != 0 ? errno : ENOMEM;
        release();
        errno = err;
        return -1;
    }
    return 0;
}

void fjob_abort(void)
{
    if (g.j != NULL)
        release();
}
