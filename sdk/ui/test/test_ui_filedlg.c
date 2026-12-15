// Host tests for the file dialog (sdk/ui, task 9.2.21): the folder rules in
// ui_filedir.c directly, then the dialog against the fake window manager, on a
// tree made under mkdtemp. Run with `make test`.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_DOWN 0x51

static char root[64];

static void touch(const char *rel)
{
    char p[300];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    int fd = open(p, O_WRONLY | O_CREAT, 0644);
    assert(fd >= 0);
    close(fd);
}

static void make_tree(void)
{
    snprintf(root, sizeof root, "/tmp/uifd.XXXXXX");
    assert(mkdtemp(root) != NULL);
    char p[300];
    snprintf(p, sizeof p, "%s/sub", root);
    assert(mkdir(p, 0755) == 0);
    touch("a.md");
    touch("B.txt");
    touch("c.MD");
    touch(".hid");
    touch("sub/in.txt");
}

static void rm_tree(void)
{
    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    assert(system(cmd) == 0);
}

static const char *path_of(const char *rel)
{
    static char buf[4][300];
    static int i;
    i = (i + 1) % 4;
    snprintf(buf[i], sizeof buf[i], "%s/%s", root, rel);
    return buf[i];
}

static void quiet(bool on)
{
    static int saved = -1;
    fflush(stderr);
    if (on) {
        saved = dup(2);
        int null = open("/dev/null", O_WRONLY);
        assert(saved >= 0 && null >= 0);
        dup2(null, 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

// ---- The folder rules ----------------------------------------------------------

static void test_filter(void)
{
    ui_fd_filter f;
    assert(ui__fd_filter_parse("Markdown|*.md;*.markdown|All files|*", &f) == 0);
    assert(f.n == 2 && strcmp(f.label[0], "Markdown") == 0);
    assert(strcmp(f.pats[0], "*.md;*.markdown") == 0 && strcmp(f.pats[1], "*") == 0);
    ui__fd_filter_free(&f);
    assert(ui__fd_filter_parse(NULL, &f) == 0 && f.n == 0);

    const char *bad[] = { "", "x", "x|", "|*", "x|*|y", "x|;", "x|*;", "x||y|*" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        errno = 0;
        assert(ui__fd_filter_parse(bad[i], &f) == -1 && errno == EINVAL);
    }
    assert(ui__fd_match("*.md;*.markdown", "x.markdown") && !ui__fd_match("*.md", "x.mdx"));
    assert(ui__fd_match(NULL, "anything") && ui__fd_match("*", ".hid"));
}

static void test_join_parent(void)
{
    char out[300];
    assert(ui__fd_join("/a/b", "c", out, sizeof out) == 0 && strcmp(out, "/a/b/c") == 0);
    assert(ui__fd_join("/a/b", "../c/./d/", out, sizeof out) == 0 && strcmp(out, "/a/c/d") == 0);
    assert(ui__fd_join("/a", "/x//y", out, sizeof out) == 0 && strcmp(out, "/x/y") == 0);
    assert(ui__fd_join("/a", "../../..", out, sizeof out) == 0 && strcmp(out, "/") == 0);
    assert(ui__fd_join("/", "x", out, sizeof out) == 0 && strcmp(out, "/x") == 0);
    char big[400];
    memset(big, 'x', 300);
    big[300] = '\0';
    errno = 0;
    assert(ui__fd_join("/", big, out, sizeof out) == -1 && errno == ENAMETOOLONG);
    errno = 0;
    assert(ui__fd_join("/a", "bcd", out, 4) == -1 && errno == ENAMETOOLONG);

    ui__fd_parent("/a/b", out);
    assert(strcmp(out, "/a") == 0);
    ui__fd_parent("/a", out);
    assert(strcmp(out, "/") == 0);
    ui__fd_parent("/", out);
    assert(strcmp(out, "/") == 0);

    assert(ui__fd_readonly("/") && ui__fd_readonly("/sys") && ui__fd_readonly("/sys/x/y"));
    assert(!ui__fd_readonly("/sysx") && !ui__fd_readonly("/sd") && !ui__fd_readonly("/tmp"));
}

static void test_read(void)
{
    ui_fd_entry *e;
    int n = ui__fd_read(root, NULL, false, &e);
    assert(n == 5);
    const char *want[] = { "sub", ".hid", "a.md", "B.txt", "c.MD" };
    for (int i = 0; i < n; i++)
        assert(strcmp(e[i].name, want[i]) == 0 && e[i].dir == (i == 0));
    ui__fd_free(e, n);

    n = ui__fd_read(root, "*.md", false, &e);   // folders stay, fnmatch is case-sensitive
    assert(n == 2 && e[0].dir && strcmp(e[1].name, "a.md") == 0);
    ui__fd_free(e, n);

    errno = 0;
    assert(ui__fd_read(path_of("nope"), NULL, false, &e) == -1 && errno == ENOENT);
}

// ---- The dialog -----------------------------------------------------------------

static ui_window *setup(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("Owner", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    fake_clear();
    return win;
}

static void key(ui_window *dlg, int hid)
{
    int id = ui_window_id(dlg);
    fake_key(id, hid, 0, 0, true);
    fake_key(id, hid, 0, 0, false);
    assert(ui_dispatch() == 0);
}

static ui_widget *button(ui_widget *dlg, const char *label)
{
    for (ui_widget *c = dlg->first; c != NULL; c = c->next) {
        if ((c->flags & UI_FOCUSABLE) && strcmp(ui_widget_text(c), label) == 0)
            return c;
    }
    return NULL;
}

static void click(ui_widget *w)
{
    int x, y, cw, ch;
    ui_widget_rect(w, &x, &y, &cw, &ch);
    int id = ui_window_id(ui__root(w));
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, true);
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, false);
    assert(ui_dispatch() == 0);
}

// The dialog's widgets by creation order: tag, folder label, Up, list, label,
// field, then (with a filter) label and drop-down.
static ui_widget *nth(ui_widget *dlg, int n)
{
    ui_widget *c = dlg->first;
    while (n-- > 0)
        c = c->next;
    return c;
}
#define LIST(d) nth(d, 3)
#define FIELD(d) nth(d, 5)
#define DROPDOWN(d) nth(d, 7)

// The row names, comma separated; the "../" row (the parent folder) is left
// out: parent_row() tests it.
static const char *rows(ui_widget *dlg)
{
    static char buf[300];
    buf[0] = '\0';
    ui_widget *l = LIST(dlg);
    for (int i = 0; i < ui_list_count(l); i++) {
        if (strcmp(ui_list_text(l, i), "../") == 0 && ui_list_data(l, i) == 2)
            continue;
        if (buf[0] != '\0')
            strcat(buf, ",");
        strcat(buf, ui_list_text(l, i));
    }
    return buf;
}

// The "../" row's index: 0 when there is one, else -1.
static int parent_row(ui_widget *dlg)
{
    ui_widget *l = LIST(dlg);
    return ui_list_count(l) > 0 && ui_list_data(l, 0) == 2 ? 0 : -1;
}

// Row i of the entries, after the "../" row when there is one.
static void select_row(ui_widget *dlg, int i)
{
    ui_list_select(LIST(dlg), i + (parent_row(dlg) == 0 ? 1 : 0), true);
}

static struct {
    int n, result;
    char path[300];
} got;

static void on_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)user;
    got.n++;
    got.result = *(int *)arg;
    const char *p = ui_file_dialog_path(w);
    snprintf(got.path, sizeof got.path, "%s", p != NULL ? p : "");
}

static ui_window *open_dialog(ui_window *owner, ui_file_mode mode, const char *path,
                              const char *filter)
{
    memset(&got, 0, sizeof got);
    ui_window *d = ui_file_dialog(owner, mode, NULL, path, filter, on_done, NULL);
    assert(d != NULL && ui_dispatch() == 0);
    return d;
}

// Answers the message box a dialog opened: pressing `answer` (a button label).
static ui_window *fdlg;
static const char *answer;
static int answered;

static void answer_box(int id, void *user)
{
    (void)id, (void)user;
    ui_widget *box = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying && r != fdlg)
            box = r;
    }
    assert(box != NULL);
    answered++;
    click(button(box, answer));
}

// Types text into the field and presses Enter there; a box it opens is answered.
static void type_enter(ui_window *d, const char *text, const char *ans)
{
    fdlg = d;
    answer = ans;
    answered = 0;
    ui_widget_set_text(FIELD(d), text);
    ui_widget_focus(FIELD(d));
    if (ans != NULL)
        ui_timer(10, false, answer_box, NULL);
    key(d, HID_ENTER);
    assert(ans == NULL || answered == 1);
}

static void test_browse(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, UI_FILE_OPEN, root, "Markdown|*.md|All files|*");
    assert(fake_count("owner 1 modal \"Open\"") == 1);
    assert(strcmp(rows(d), "sub/,a.md") == 0);
    assert(strcmp(ui_widget_text(FIELD(d)), "") == 0);

    select_row(d, 0);   // sub/: Enter enters it
    key(d, HID_ENTER);
    assert(strcmp(rows(d), "") == 0);   // *.md hides in.txt
    assert(parent_row(d) == 0);         // "../" does what Up does
    ui_list_select(LIST(d), 0, true);
    key(d, HID_ENTER);
    assert(strcmp(rows(d), "sub/,a.md") == 0);
    select_row(d, 0);   // sub/ again
    key(d, HID_ENTER);
    assert(strcmp(rows(d), "") == 0);
    key(d, HID_BACKSPACE);
    assert(strcmp(rows(d), "sub/,a.md") == 0);

    // The type drop-down: all files.
    ui_widget_focus(DROPDOWN(d));
    key(d, HID_DOWN);
    assert(strcmp(rows(d), "sub/,.hid,a.md,B.txt,c.MD") == 0);

    // Selecting a file copies its name; Up from a folder, then the Up button.
    ui_widget_focus(LIST(d));
    select_row(d, 0);
    key(d, HID_ENTER);
    assert(strcmp(rows(d), "in.txt") == 0);
    click(button(d, "Up"));
    assert(strcmp(rows(d), "sub/,.hid,a.md,B.txt,c.MD") == 0);

    // A typed relative folder, an absolute one, a pattern.
    type_enter(d, "sub", NULL);
    assert(strcmp(rows(d), "in.txt") == 0 && strcmp(ui_widget_text(FIELD(d)), "") == 0);
    type_enter(d, "..", NULL);
    assert(strcmp(rows(d), "sub/,.hid,a.md,B.txt,c.MD") == 0);
    type_enter(d, "*.txt", NULL);
    assert(strcmp(rows(d), "sub/,B.txt") == 0 && got.n == 0);

    key(d, 0x29);   // Esc
    assert(got.n == 1 && got.result == UI_ID_CANCEL && strcmp(got.path, "") == 0);
    ui_exit();
}

static void test_open(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, UI_FILE_OPEN, path_of("a.md"), NULL);
    assert(strcmp(ui_widget_text(FIELD(d)), "a.md") == 0);
    type_enter(d, "nofile", "OK");   // a box, then the dialog stays
    assert(got.n == 0);
    type_enter(d, "a.md", NULL);
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.path, path_of("a.md")) == 0);

    // The last folder is remembered: NULL path starts in sub.
    d = open_dialog(win, UI_FILE_OPEN, path_of("sub"), NULL);
    type_enter(d, "in.txt", NULL);
    assert(got.n == 1 && strcmp(got.path, path_of("sub/in.txt")) == 0);
    d = open_dialog(win, UI_FILE_OPEN, NULL, NULL);
    assert(strcmp(rows(d), "in.txt") == 0);
    click(button(d, "Open"));   // empty field, nothing picked: stays
    assert(got.n == 0);
    select_row(d, 0);
    ui_widget_focus(LIST(d));
    key(d, HID_ENTER);
    assert(got.n == 1 && strcmp(got.path, path_of("sub/in.txt")) == 0);

    // A missing start folder falls back to the cwd; a file's folder + name.
    d = open_dialog(win, UI_FILE_OPEN, path_of("nodir/x"), NULL);
    assert(ui_list_count(LIST(d)) >= 0);
    click(button(d, "Cancel"));
    assert(got.n == 1 && got.result == UI_ID_CANCEL);
    ui_exit();
}

static void test_save(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, UI_FILE_SAVE, root, NULL);
    assert(fake_count("modal \"Save As\"") == 1 && button(d, "Save") != NULL);
    type_enter(d, "B.txt", "No");   // exists: asked, No stays
    assert(got.n == 0);
    type_enter(d, "B.txt", "Yes");
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.path, path_of("B.txt")) == 0);

    d = open_dialog(win, UI_FILE_SAVE, root, NULL);
    type_enter(d, "new.txt", NULL);   // a new file: no question
    assert(got.n == 1 && strcmp(got.path, path_of("new.txt")) == 0);

    d = open_dialog(win, UI_FILE_SAVE, root, NULL);
    type_enter(d, "/sys/x.txt", "OK");   // read-only, whether or not /sys exists
    assert(got.n == 0);
    type_enter(d, "/sysx/x.txt", "OK");   // not read-only, but the folder is missing
    assert(got.n == 0);
    type_enter(d, "nodir/x.txt", "OK");
    assert(got.n == 0);
    click(button(d, "Cancel"));
    ui_exit();
}

static ui_window *run_box;

static void pick_in_box(int id, void *user)
{
    (void)id, (void)user;
    ui_widget *box = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying)
            box = r;
    }
    assert(box != NULL);
    run_box = box;
    ui_widget_set_text(FIELD(box), "a.md");
    click(button(box, "Open"));
}

static void test_run(void)
{
    ui_window *win = setup();
    char buf[300];
    snprintf(buf, sizeof buf, "%s/", root);
    ui_timer(10, false, pick_in_box, NULL);
    assert(ui_file_dialog_run(win, UI_FILE_OPEN, NULL, NULL, buf, sizeof buf) == UI_ID_OK);
    assert(strcmp(buf, path_of("a.md")) == 0);

    char small[20];   // holds the start (the tree's root), not the picked file
    assert(strlen(root) < sizeof small - 1);
    strcpy(small, root);
    ui_timer(10, false, pick_in_box, NULL);
    quiet(true);
    errno = 0;
    assert(ui_file_dialog_run(win, UI_FILE_OPEN, NULL, NULL, small, sizeof small) == -1);
    quiet(false);
    assert(errno == ENAMETOOLONG && strcmp(small, root) == 0);   // never written
    ui_exit();
}

static void test_errors(void)
{
    ui_window *win = setup();
    quiet(true);
    errno = 0;
    assert(ui_file_dialog(win, (ui_file_mode)5, NULL, NULL, NULL, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_file_dialog(win, UI_FILE_OPEN, NULL, NULL, "x|", NULL, NULL) == NULL && errno == EINVAL);
    char buf[10] = "";
    errno = 0;
    assert(ui_file_dialog_run(win, UI_FILE_OPEN, NULL, "bad", buf, sizeof buf) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_file_dialog_run(win, UI_FILE_OPEN, NULL, NULL, NULL, 10) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_file_dialog_run(win, UI_FILE_OPEN, NULL, NULL, buf, 0) == -1 && errno == EINVAL);

    ui_window *mb = ui_message_box(win, "t", "x", 0, NULL, NULL);
    ui_window *ib = ui_input_box(win, "t", "p", "", 0, NULL, NULL);
    assert(mb != NULL && ib != NULL && ui_dispatch() == 0);
    errno = 0;
    assert(ui_file_dialog_path(mb) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_file_dialog_path(ib) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_file_dialog_path(win) == NULL && errno == EINVAL);

    ui_window *fd = ui_file_dialog(win, UI_FILE_OPEN, NULL, root, NULL, NULL, NULL);
    assert(fd != NULL && ui_dispatch() == 0);
    errno = 0;
    assert(ui_input_box_text(fd) == NULL && errno == EINVAL);
    assert(ui_file_dialog_path(fd) == NULL);   // nothing picked yet
    quiet(false);
    ui_exit();
}

static void select_sub(int id, void *user)
{
    (void)id, (void)user;
    ui_widget *box = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying)
            box = r;
    }
    assert(box != NULL);
    ui_widget_set_text(FIELD(box), "sub");
    click(button(box, "Select"));
}

static void test_folder(void)
{
    ui_window *win = setup();
    // Only folders; nothing selected: Select returns the folder shown.
    ui_window *d = open_dialog(win, UI_FILE_FOLDER, root, NULL);
    assert(fake_count("modal \"Select Folder\"") == 1 && button(d, "Select") != NULL);
    assert(strcmp(rows(d), "sub/") == 0 && strcmp(ui_widget_text(FIELD(d)), "") == 0);
    click(button(d, "Select"));
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.path, root) == 0);

    // A selected row is picked by Select; Enter on it only enters.
    d = open_dialog(win, UI_FILE_FOLDER, root, NULL);
    select_row(d, 0);
    click(button(d, "Select"));
    assert(got.n == 1 && strcmp(got.path, path_of("sub")) == 0);
    d = open_dialog(win, UI_FILE_FOLDER, root, NULL);
    select_row(d, 0);
    ui_widget_focus(LIST(d));
    key(d, HID_ENTER);
    assert(got.n == 0 && strcmp(rows(d), "") == 0);
    click(button(d, "Select"));   // now in sub, nothing selected
    assert(got.n == 1 && strcmp(got.path, path_of("sub")) == 0);

    // Typed folders: relative, absolute, "..", missing, a file.
    d = open_dialog(win, UI_FILE_FOLDER, path_of("sub"), NULL);
    type_enter(d, "..", NULL);
    assert(got.n == 1 && strcmp(got.path, root) == 0);
    d = open_dialog(win, UI_FILE_FOLDER, root, NULL);
    type_enter(d, "sub", NULL);
    assert(got.n == 1 && strcmp(got.path, path_of("sub")) == 0);
    d = open_dialog(win, UI_FILE_FOLDER, "/", NULL);
    type_enter(d, "nodir", "OK");
    assert(got.n == 0);
    type_enter(d, "a.md", "OK");
    assert(got.n == 0);
    type_enter(d, path_of("sub"), NULL);
    assert(got.n == 1 && strcmp(got.path, path_of("sub")) == 0);

    // A file as the start: its folder, the field empty. "/" can be the result.
    d = open_dialog(win, UI_FILE_FOLDER, path_of("a.md"), NULL);
    assert(strcmp(ui_widget_text(FIELD(d)), "") == 0 && strcmp(rows(d), "sub/") == 0);
    click(button(d, "Cancel"));
    d = open_dialog(win, UI_FILE_FOLDER, "/", NULL);
    click(button(d, "Select"));
    assert(got.n == 1 && strcmp(got.path, "/") == 0);

    // _run copies the result; a filter is refused.
    char buf[300];
    snprintf(buf, sizeof buf, "%s", root);
    ui_timer(10, false, select_sub, NULL);
    assert(ui_file_dialog_run(win, UI_FILE_FOLDER, NULL, NULL, buf, sizeof buf) == UI_ID_OK);
    assert(strcmp(buf, path_of("sub")) == 0);
    quiet(true);
    errno = 0;
    assert(ui_file_dialog(win, UI_FILE_FOLDER, NULL, NULL, "All|*", NULL, NULL) == NULL && errno == EINVAL);
    quiet(false);
    ui_exit();
}

int main(void)
{
    make_tree();
    test_filter();
    test_join_parent();
    test_read();
    test_browse();
    test_open();
    test_save();
    test_run();
    test_folder();
    test_errors();
    rm_tree();
    printf("test_ui_filedlg: all passed\n");
    return 0;
}
