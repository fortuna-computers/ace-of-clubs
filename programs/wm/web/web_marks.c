// web_marks.c: see web_marks.h.
#include "web_marks.h"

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
        || snprintf(m.path, sizeof m.path, "%s/.web-bookmarks", home) >= (int)sizeof m.path) {
        fprintf(stderr, "web: no HOME: bookmarks off\n");
        return false;
    }
    bool from_rom = false;
    if (bm_load_or_default(m.list, m.path, "/sys/etc/web/bookmarks", &from_rom) != 0)
        fprintf(stderr, "web: %s: %s\n", m.path, strerror(errno));
    else if (from_rom)
        fprintf(stderr, "web: bookmarks: defaults from /sys/etc/web/bookmarks\n");
    m.usable = true;
    return true;
}

bool marks_usable(void)
{
    return m.usable;
}

// url without a leading "http://" or "https://".
static const char *without_scheme(const char *url)
{
    if (strncasecmp(url, "https://", 8) == 0)
        return url + 8;
    if (strncasecmp(url, "http://", 7) == 0)
        return url + 7;
    return url;
}

// The label of bookmark i: the title, or the URL without its scheme; cut at a UTF-8 boundary
// with "..." when it is longer than the WM allows.
static void make_label(int i, char *out)
{
    const char *t = bm_title(m.list, i);
    if (t[0] == '\0') {
        t = without_scheme(bm_url(m.list, i));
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

void marks_default_title(const char *url, const char *link_text, char *out, size_t size)
{
    const char *t = link_text != NULL && link_text[0] != '\0' ? link_text : url;
    if (t == url)
        t = without_scheme(t);
    size_t cut = strlen(t);
    if (cut > BM_TITLE_MAX)
        cut = BM_TITLE_MAX;
    if (cut > size - 1)
        cut = size - 1;
    if (cut < strlen(t))   // at a UTF-8 boundary
        while (cut > 0 && ((unsigned char)t[cut] & 0xC0) == 0x80)
            cut--;
    memcpy(out, t, cut);
    out[cut] = '\0';
}

void marks_add(ui_window *owner, const char *url, const char *initial)
{
    if (!m.usable)
        return;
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
