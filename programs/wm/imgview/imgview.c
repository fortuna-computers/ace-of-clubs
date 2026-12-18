// imgview: the Image Viewer (task 9.26). One picture (PNG, JPEG, GIF, BMP, FVB, .fvb.gz) fitted to
// the window in the card's 16 colors, on the image library (<image.h>). No zoom: a resize
// converts the decoded picture again, after a short pause.
//
//   imgview [file]
#include <ace/path.h>
#include <dirent.h>
#include <errno.h>
#include <image.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wm_client.h>
#include <zlib.h>

#include "iv_core.h"
#include "ui.h"
#include "ui_hid.h"
#include <file_util.h>
#include <path_util.h>

#define IV_PIXED "/sys/wm/pixed"
#define WIN_W 560
#define WIN_H 400
#define FILE_MAX (16u * 1024 * 1024)   // largest file read (a gunzipped FVB is far smaller)
#define RESIZE_MS 300
#define DIR_MAX_NAMES 4096

enum { M_OPEN = 1, M_EDIT, M_EXIT, M_PREV, M_NEXT, M_FS, M_ORDERED, M_NONE, M_ABOUT };

extern char **environ;

static struct {
    ui_window *win;
    ui_widget *area;     // the backdrop: face color, the empty-state text, the picture keys
    ui_widget *image;    // the picture, centered in the area
    ui_widget *status;
    int slot;            // the card image slot, allocated once and reused
    int timer;           // the pending re-convert after a resize; 0 none
    img_dither dither;
    char path[ACE_PATH_SIZE];   // the picture shown; "" before the first one
    img_rgb rgb;         // the decoded source (rgb.rgb NULL: none), at the scale img_decode_fit chose
    int src_w, src_h;    // the file's own size, for the status line
    int min_w, min_h;    // the decode's minimum: the screen's size
    void *fvb;           // the last FVB uploaded, for UI_LOST
    size_t fvb_n;
    int shown_w, shown_h;   // its size on the card; 0 when the image widget is hidden
    bool no_memory;      // the card had no room even at half size
} app;

static void say(const char *fmt, const char *a, const char *b)
{
    char text[PATH_MAX + 80];
    snprintf(text, sizeof text, fmt, a, b);
    ui_message_box_run(app.win, "Image Viewer", text, UI_MB_OK | UI_MB_ERROR);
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

// ---- Menus --------------------------------------------------------------------------------------

static void send_menu(void)
{
    unsigned edit = iv_is_fvb(app.path) ? 0 : WM_MENU_DISABLED;
    unsigned fs = app.dither == IMG_DITHER_FS ? WM_MENU_CHECKED : 0;
    unsigned ordered = app.dither == IMG_DITHER_ORDERED ? WM_MENU_CHECKED : 0;
    unsigned none = app.dither == IMG_DITHER_NONE ? WM_MENU_CHECKED : 0;
    wm_menu_item src[] = {
        { 0, 0, 0, 0, 0, "File" },
        { 1, 0, M_OPEN, WM_MOD_CTRL, 'o', "Open..." },
        { 1, edit, M_EDIT, WM_MOD_CTRL, 'e', "Edit in Pixel Editor" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, 0, M_EXIT, 0, 0, "Exit" },
        { 0, 0, 0, 0, 0, "View" },
        { 1, 0, M_PREV, 0, WM_KEY_HID(HID_PAGEUP), "Previous" },
        { 1, 0, M_NEXT, 0, WM_KEY_HID(HID_PAGEDOWN), "Next" },
        { 1, WM_MENU_SEPARATOR, 0, 0, 0, NULL },
        { 1, fs, M_FS, 0, 0, "Floyd-Steinberg" },
        { 1, ordered, M_ORDERED, 0, 0, "Ordered" },
        { 1, none, M_NONE, 0, 0, "None" },
    };
    static wm_menu_item all[sizeof src / sizeof src[0] + 2];
    size_t n = sizeof src / sizeof src[0];
    memcpy(all, src, sizeof src);
    all[n++] = (wm_menu_item){ 0, 0, 0, 0, 0, "Help" };
    all[n++] = (wm_menu_item){ 1, 0, M_ABOUT, 0, 0, "About" };
    ui_window_set_menu(app.win, all, n);
}

// ---- Showing --------------------------------------------------------------------------------------

static const char *dither_name(void)
{
    return app.dither == IMG_DITHER_FS ? "Floyd-Steinberg" : app.dither == IMG_DITHER_ORDERED ? "Ordered" : "None";
}

static void set_status(const char *text)
{
    ui_widget_set_text(app.status, text);
}

static void hide_image(void)
{
    ui_widget_show(app.image, false);
    app.shown_w = app.shown_h = 0;
}

static void place_image(void)
{
    if (app.shown_w == 0)
        return;
    int aw, ah, x, y;
    ui_widget_rect(app.area, NULL, NULL, &aw, &ah);
    iv_center(app.shown_w, app.shown_h, aw, ah, &x, &y);
    ui_widget_move(app.image, x, y, app.shown_w, app.shown_h);
}

// Fit the source into w x h, dither it and upload it. 0, or -1 with errno.
static int convert_and_upload(int w, int h)
{
    img_rgb fit = { 0 };
    void *fvb = NULL;
    size_t n = 0;
    if (img_fit(&app.rgb, w, h, &fit) < 0)
        return -1;
    int r = img_to_fvb(&fit, app.dither, &fvb, &n);
    int fw = fit.w, fh = fit.h;
    img_rgb_free(&fit);
    if (r < 0)
        return -1;
    if (wm_upload(app.slot, fvb, n) < 0) {
        int e = errno;
        free(fvb);
        errno = e;
        return -1;
    }
    free(app.fvb);
    app.fvb = fvb;
    app.fvb_n = n;
    app.shown_w = fw;
    app.shown_h = fh;
    return 0;
}

// Convert the source for the area as it is now and show it.
static void present(void)
{
    if (app.rgb.rgb == NULL)
        return;
    int aw, ah;
    ui_widget_rect(app.area, NULL, NULL, &aw, &ah);
    app.no_memory = false;
    int r = convert_and_upload(aw, ah);
    if (r < 0 && errno == ENOMEM)
        r = convert_and_upload(aw / 2 > 0 ? aw / 2 : 1, ah / 2 > 0 ? ah / 2 : 1);
    char status[PATH_MAX + 120];
    if (r < 0) {
        fprintf(stderr, "imgview: %s: %s\n", app.path, strerror(errno));
        app.no_memory = true;
        hide_image();
        snprintf(status, sizeof status, "%s  %dx%d  (%s)", path_base(app.path), app.src_w, app.src_h, strerror(errno));
    } else {
        place_image();
        ui_image_set(app.image, app.slot, app.shown_w, app.shown_h);
        ui_widget_show(app.image, true);
        // A progressive JPEG too big to decode whole comes at 1/8: say so.
        bool preview = app.rgb.w < app.min_w && app.rgb.h < app.min_h && app.rgb.w < app.src_w;
        snprintf(status, sizeof status, "%s  %dx%d -> %dx%d  (%s%s)", path_base(app.path), app.src_w, app.src_h,
                 app.shown_w, app.shown_h, dither_name(), preview ? ", preview" : "");
    }
    set_status(status);
    ui_widget_invalidate(app.area);
}

// ---- Loading ------------------------------------------------------------------------------------

// A gzipped file, gunzipped in memory (zlib). NULL with errno.
static void *read_gz(const char *path, size_t *len)
{
    gzFile gz = gzopen(path, "rb");
    if (gz == NULL)
        return NULL;
    size_t cap = 64 * 1024, n = 0;
    unsigned char *buf = malloc(cap);
    while (buf != NULL) {
        if (n == cap) {
            if (cap >= FILE_MAX) {
                free(buf);
                gzclose(gz);
                errno = EFBIG;
                return NULL;
            }
            unsigned char *bigger = realloc(buf, cap * 2);
            if (bigger == NULL) {
                free(buf);
                buf = NULL;
                break;
            }
            buf = bigger;
            cap *= 2;
        }
        int got = gzread(gz, buf + n, (unsigned)(cap - n));
        if (got < 0) {
            free(buf);
            gzclose(gz);
            errno = EINVAL;   // not gzip data
            return NULL;
        }
        if (got == 0)
            break;
        n += (size_t)got;
    }
    gzclose(gz);
    if (buf == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    *len = n;
    return buf;
}

static const char *reason(int err)
{
    switch (err) {
    case EINVAL:
        return "not an image this viewer reads";
    case EFBIG:
        return "too large (over 50 megapixels for JPEG and PNG, 1 for the other formats)";
    case ENOMEM:
        return "out of memory";
    default:
        return strerror(err);
    }
}

static bool ends_in_gz(const char *path)
{
    size_t len = strlen(path);
    return len >= 3 && strcasecmp(path + len - 3, ".gz") == 0;
}

// Show path (absolute or relative to cwd). On failure a box says why and the old picture stays.
static bool load(const char *arg)
{
    char cwd[PATH_MAX], path[ACE_PATH_SIZE];
    if (getcwd(cwd, sizeof cwd) == NULL)
        strcpy(cwd, "/");
    size_t n = 0;
    void *data = NULL;
    if (!ace_path_resolve(cwd, arg, path, sizeof path))
        errno = ENAMETOOLONG;
    else
        data = ends_in_gz(path) ? read_gz(path, &n) : file_read_all(path, FILE_MAX, &n);
    img_rgb rgb = { 0 };
    int src_w = 0, src_h = 0;
    const wm_info *scr = wm_screen();
    int min_w = scr != NULL && scr->width > 0 ? scr->width : 640;
    int min_h = scr != NULL && scr->height > 0 ? scr->height : 480;
    if (data != NULL && (img_info(data, n, &src_w, &src_h) < 0 ||
                         img_decode_fit(data, n, min_w, min_h, ui_color(UI_COLOR_FACE), &rgb) < 0)) {
        int e = errno;
        free(data);
        data = NULL;
        errno = e;
    }
    if (data == NULL) {
        say("Can't open %s: %s", arg, reason(errno));
        return false;
    }
    free(data);
    img_rgb_free(&app.rgb);
    app.rgb = rgb;
    app.src_w = src_w;
    app.src_h = src_h;
    app.min_w = min_w;
    app.min_h = min_h;
    snprintf(app.path, sizeof app.path, "%s", path);
    char title[PATH_MAX + 20];
    snprintf(title, sizeof title, "%s - Image Viewer", path_base(path));
    ui_window_set_title(app.win, title);
    send_menu();
    present();
    return true;
}

// 1: a picture was loaded; 0: the user cancelled; -1: the file failed to load (the box said why).
static int open_dialog(void)
{
    char path[ACE_PATH_SIZE];
    snprintf(path, sizeof path, "%s", app.path);
    int r = ui_file_dialog_run(app.win, UI_FILE_OPEN, "Open",
                               "Images|*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.fvb;*.fvb.gz|All files|*", path, sizeof path);
    if (r != UI_ID_OK)
        return 0;
    return load(path) ? 1 : -1;
}

// Open the picture after (dir 1) or before (dir -1) the current one in its folder.
static void step(int dir)
{
    if (app.path[0] == '\0')
        return;
    char folder[ACE_PATH_SIZE];
    snprintf(folder, sizeof folder, "%s", app.path);
    char *slash = strrchr(folder, '/');
    if (slash == NULL)
        return;
    slash[slash == folder ? 1 : 0] = '\0';
    DIR *d = opendir(folder);
    if (d == NULL) {
        say("Can't read the folder %s: %s", folder, strerror(errno));
        return;
    }
    char **names = calloc(DIR_MAX_NAMES, sizeof *names);
    int count = 0;
    struct dirent *e;
    while (names != NULL && count < DIR_MAX_NAMES && (e = readdir(d)) != NULL)
        if (iv_is_image(e->d_name) && (names[count] = strdup(e->d_name)) != NULL)
            count++;
    closedir(d);
    const char *next = names != NULL ? iv_neighbor((const char *const *)names, count, path_base(app.path), dir) : NULL;
    if (next != NULL && strcmp(next, path_base(app.path)) != 0) {
        char path[ACE_PATH_SIZE];
        snprintf(path, sizeof path, "%s%s%s", folder, strcmp(folder, "/") == 0 ? "" : "/", next);
        load(path);
    }
    for (int i = 0; i < count; i++)
        free(names[i]);
    free(names);
}

// ---- Window ---------------------------------------------------------------------------------------

// The backdrop is what takes the keyboard: Left and Right step through the folder.
static int area_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_PAINT) {
        int width, height;
        ui_widget_rect(w, NULL, NULL, &width, &height);
        ui_draw_rect(w, 0, 0, width, height, ui_color(UI_COLOR_FACE), true);
        const char *text = app.no_memory ? "Not enough graphics memory" : app.rgb.rgb == NULL ? "Open an image (Ctrl+O)" : NULL;
        if (text != NULL)
            ui_draw_text(w, (width - ui_text_width(w, text)) / 2, (height - ui_font_height(w)) / 2, text,
                         ui_color(UI_COLOR_TEXT), -1);
        return 1;
    }
    if (msg == UI_MSG_KEY_DOWN) {
        int hid = ((ui_key *)arg)->hid;
        if (hid == HID_LEFT || hid == HID_RIGHT) {
            step(hid == HID_RIGHT ? 1 : -1);
            return 1;
        }
        return 0;
    }
    return ui_default_proc(w, msg, arg);
}

static void layout(int w, int h)
{
    int lh = ui_font_height(app.status) + 4;
    ui_widget_move(app.area, 0, 0, w, h > lh ? h - lh : 1);
    ui_widget_move(app.status, 0, h > lh ? h - lh : 0, w, lh);
}

static void on_timer(int id, void *user)
{
    (void)id;
    (void)user;
    app.timer = 0;
    present();
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)user;
    const ui_size *s = arg;
    layout(s->w, s->h);
    place_image();
    if (app.rgb.rgb == NULL)
        return;
    if (app.timer != 0)
        ui_timer_cancel(app.timer);
    app.timer = ui_timer(RESIZE_MS, false, on_timer, NULL);
}

static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    if (app.fvb != NULL && wm_upload(app.slot, app.fvb, app.fvb_n) < 0)
        fprintf(stderr, "imgview: upload again: %s\n", strerror(errno));
}

static void set_dither(img_dither d)
{
    app.dither = d;
    send_menu();
    present();
}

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
        if (iv_is_fvb(app.path)) {
            char *argv[] = { IV_PIXED, app.path, NULL };
            int err = start(argv);
            if (err != 0)
                say("Can't start %s: %s", IV_PIXED, strerror(err));
        }
        break;
    case M_EXIT:
        ui_quit();
        break;
    case M_PREV:
        step(-1);
        break;
    case M_NEXT:
        step(1);
        break;
    case M_FS:
        set_dither(IMG_DITHER_FS);
        break;
    case M_ORDERED:
        set_dither(IMG_DITHER_ORDERED);
        break;
    case M_NONE:
        set_dither(IMG_DITHER_NONE);
        break;
    case M_ABOUT:
        ui_message_box_run(app.win, "Image Viewer",
                           "Shows PNG, JPEG, GIF, BMP and FVB pictures fitted to the window, in the card's 16 colors.",
                           UI_MB_OK | UI_MB_INFO);
        break;
    }
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: imgview [file]\n");
        return 2;
    }
    if (ui_init() != 0) {
        fprintf(stderr, "imgview: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    app.slot = wm_image_alloc();
    app.win = app.slot >= 0 ? ui_window_new("Image Viewer", WIN_W, WIN_H, UI_RESIZABLE) : NULL;
    if (app.win != NULL) {
        app.area = ui_widget_new(app.win, area_proc, 0, 0, WIN_W, WIN_H, 0);
        app.status = ui_label_new(app.win, 0, 0, WIN_W, 1, "");
    }
    if (app.area != NULL && app.status != NULL)
        app.image = ui_image_new(app.area, 0, 0, 1, 1, -1, 0, 0);
    if (app.image == NULL) {
        fprintf(stderr, "imgview: can't make the window: %s\n", strerror(errno));
        ui_exit();
        return 1;
    }
    ui_widget_set_flags(app.area, UI_FOCUSABLE);
    hide_image();
    app.dither = IMG_DITHER_FS;
    layout(WIN_W, WIN_H);
    ui_on(app.win, UI_MENU, on_menu, NULL);
    ui_on(app.win, UI_RESIZED, on_resized, NULL);
    ui_on(app.win, UI_LOST, on_lost, NULL);
    ui_timer(1000, true, reap, NULL);
    send_menu();
    ui_widget_focus(app.area);

    // No file, or one that can't be read: the window stays empty ("Open an image") when none was
    // asked for; after a failed one, the Open dialog until a picture shows or the user cancels.
    if (argc == 2 && !load(argv[1])) {
        int r;
        do
            r = open_dialog();
        while (r < 0);
        if (r == 0) {
            ui_exit();
            return 1;
        }
    }
    ui_run();
    img_rgb_free(&app.rgb);
    free(app.fvb);
    wm_image_free(app.slot);
    ui_exit();
    return 0;
}
