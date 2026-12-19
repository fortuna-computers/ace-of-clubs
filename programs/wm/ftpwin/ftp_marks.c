// ftp_marks.c: see ftp_marks.h.
#include "ftp_marks.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "bookmarks.h"
#include "ui_bookmarks.h"

static struct {
    bm_list *list;
    char path[PATH_MAX];
    bool usable;
    char label[MARKS_MENU_MAX][WM_MENU_LABEL_MAX + 1];
} m;

bool marks_load(void)
{
    const char *home = getenv("HOME");
    m.list = bm_new();
    if (m.list == NULL || home == NULL || home[0] != '/'
        || snprintf(m.path, sizeof m.path, "%s/.ftp-bookmarks", home) >= (int)sizeof m.path) {
        fprintf(stderr, "ftpwin: no HOME: bookmarks off\n");
        return false;
    }
    bool from_rom = false;
    if (bm_load_or_default(m.list, m.path, "/sys/etc/ftp/bookmarks", &from_rom) != 0)
        fprintf(stderr, "ftpwin: %s: %s\n", m.path, strerror(errno));
    else if (from_rom)
        fprintf(stderr, "ftpwin: bookmarks: defaults from /sys/etc/ftp/bookmarks\n");
    m.usable = true;
    return true;
}

bool marks_usable(void)
{
    return m.usable;
}

// The label of bookmark i: the title, or the URL without "ftp://"; cut at a UTF-8 boundary
// with "..." when it is longer than the WM allows.
static void make_label(int i, char *out)
{
    const char *t = bm_title(m.list, i);
    if (t[0] == '\0') {
        static char shown[1024];
        t = bm_url_display(bm_url(m.list, i), shown, sizeof shown);
        if (strncasecmp(t, "ftp://", 6) == 0)
            t += 6;
    }
    size_t n = strlen(t);
    if (n <= WM_MENU_LABEL_MAX) {
        memcpy(out, t, n + 1);
        return;
    }
    n = WM_MENU_LABEL_MAX - 3;
    while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80)
        n--;
    memcpy(out, t, n);
    strcpy(out + n, "...");
}

int marks_menu_items(wm_menu_item *out, int first_id, int more_id)
{
    if (!m.usable)
        return 0;
    int n = bm_count(m.list), shown = n < MARKS_MENU_MAX ? n : MARKS_MENU_MAX, k = 0;
    for (int i = 0; i < shown; i++) {
        make_label(i, m.label[i]);
        out[k++] = (wm_menu_item){ 1, 0, (uint16_t)(first_id + i), 0, 0, m.label[i] };
    }
    if (n > shown)
        out[k++] = (wm_menu_item){ 1, 0, (uint16_t)more_id, 0, 0, "More..." };
    return k;
}

const char *marks_url(int i)
{
    return m.usable && i >= 0 && i < bm_count(m.list) ? bm_url(m.list, i) : NULL;
}

static void show_error(ui_window *owner, const char *what)
{
    char text[PATH_MAX + 128];
    snprintf(text, sizeof text, "%s: %s", what, strerror(errno));
    ui_message_box_run(owner, "Bookmarks", text, UI_MB_OK | UI_MB_ERROR);
}

void marks_add(ui_window *owner, const ftp_url_t *u)
{
    if (!m.usable)
        return;
    ftp_url_t clean = *u;
    clean.dir = false;
    char url[1024];
    if (ftp_url_format(&clean, url, sizeof url) != 0) {
        show_error(owner, "Bookmark URL");
        return;
    }
    char initial[BM_TITLE_MAX + 1], whole[sizeof u->host + sizeof u->path];
    snprintf(whole, sizeof whole, "%s%s", u->host, strcmp(u->path, "/") == 0 ? "" : u->path);
    size_t cut = strlen(whole);
    if (cut > BM_TITLE_MAX) {   // at a UTF-8 boundary
        cut = BM_TITLE_MAX;
        while (cut > 0 && ((unsigned char)whole[cut] & 0xC0) == 0x80)
            cut--;
    }
    memcpy(initial, whole, cut);
    initial[cut] = '\0';
    char title[BM_TITLE_MAX + 1];
    if (ui_input_box_run(owner, "Add Bookmark", "Name:", initial, 0, title, sizeof title) != UI_ID_OK)
        return;
    if (bm_add(m.list, url, title) != 0) {
        if (errno == ENOSPC)
            ui_message_box_run(owner, "Bookmarks", "100 bookmarks: delete some first", UI_MB_OK | UI_MB_ERROR);
        else
            show_error(owner, "Add bookmark");
        return;
    }
    if (bm_save(m.list, m.path) != 0) {
        char what[PATH_MAX + 16];
        snprintf(what, sizeof what, "Can't save %s", m.path);
        show_error(owner, what);
    }
}

int marks_organize(ui_window *owner)
{
    if (!m.usable)
        return -1;
    return ui_bookmarks_run(owner, NULL, m.list, m.path);
}
