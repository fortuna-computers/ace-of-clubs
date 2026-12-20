// Font names (ui_font.h, task 18.5.2b): the FVF files loaded into card font slots 8-15, kept
// for the process with their bytes so they can be uploaded again after UI_LOST.
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_backend.h"
#include "ui_font.h"
#include "ui_internal.h"

#define MAX_LOADED 8
#define FVF_HEADER 13        // magic, version, format, cell w, cell h, columns, range count, replacement
#define FVF_MAX (256 * 1024) // a sanity cap: the shipped fonts are 1.5-4.8 KB

static const struct {
    const char *name;
    uint8_t w, h;
} builtin[5] = {
    { "Fortuna", 7, 14 }, { "Toshiba", 8, 15 }, { "VGA", 8, 16 }, { "IBM", 8, 16 }, { "Tiny5", 6, 9 },
};

static struct {
    char path[UI_FONT_NAME_MAX];
    int slot;
    uint8_t w, h;
    uint8_t *bytes;
    size_t n;
} loaded[MAX_LOADED];
static int nloaded;

// "0".."4": the number; else -1.
static int builtin_number(const char *name)
{
    if (name[0] >= '0' && name[0] <= '4' && name[1] == '\0')
        return name[0] - '0';
    return -1;
}

// Checks an FVF file's header (the sizes it promises must fit): its cell size, or false.
static bool fvf_header(const uint8_t *b, size_t n, uint8_t *w, uint8_t *h)
{
    if (n < FVF_HEADER || b[0] != 'F' || b[1] != 'F' || b[3] != 0)
        return false;
    if (b[4] == 0 || b[5] == 0 || n < (size_t)FVF_HEADER + 6u * b[8])
        return false;
    *w = b[4];
    *h = b[5];
    return true;
}

// The file whole, malloc'd; NULL and errno on failure (EINVAL: empty or over FVF_MAX).
static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    uint8_t *buf = malloc(FVF_MAX + 1);
    if (buf == NULL) {
        fclose(f);
        errno = ENOMEM;
        return NULL;
    }
    size_t got = fread(buf, 1, FVF_MAX + 1, f);
    int err = ferror(f) ? EIO : (got == 0 || got > FVF_MAX) ? EINVAL : 0;
    fclose(f);
    if (err != 0) {
        free(buf);
        errno = err;
        return NULL;
    }
    uint8_t *small = realloc(buf, got);
    *n = got;
    return small != NULL ? small : buf;
}

static int find_loaded(int slot)
{
    for (int i = 0; i < nloaded; i++)
        if (loaded[i].slot == slot)
            return i;
    return -1;
}

int ui_font_load(const char *name)
{
    if (name == NULL)
        return ui__fail("ui_font_load", EINVAL, "no name (NULL)");
    int b = builtin_number(name);
    if (b >= 0)
        return b;
    if (name[0] != '/' || strlen(name) >= UI_FONT_NAME_MAX)
        return ui__fail("ui_font_load", EINVAL, "\"%s\" is neither a font number 0-4 nor a file path", name);
    for (int i = 0; i < nloaded; i++)
        if (strcmp(loaded[i].path, name) == 0)
            return loaded[i].slot;
    if (!ui_g.connected)
        return ui__fail("ui_font_load", EINVAL, "%s: ui_init was not called", name);
    if (nloaded == MAX_LOADED)
        return ui__fail("ui_font_load", ENOSPC, "%s: %d fonts already loaded", name, MAX_LOADED);
    size_t n = 0;
    uint8_t *file = slurp(name, &n);
    if (file == NULL)
        return ui__fail("ui_font_load", errno, "%s: %s", name, strerror(errno));
    uint8_t w, h;
    if (!fvf_header(file, n, &w, &h)) {
        free(file);
        return ui__fail("ui_font_load", EINVAL, "%s: not an FVF font file", name);
    }
    int slot = uib_font_alloc();
    if (slot < 0)
        goto fail;
    if (uib_upload(slot, file, n) < 0) {
        int err = errno;
        uib_font_free(slot);
        errno = err;
        goto fail;
    }
    loaded[nloaded].slot = slot;
    loaded[nloaded].w = w;
    loaded[nloaded].h = h;
    loaded[nloaded].bytes = file;
    loaded[nloaded].n = n;
    snprintf(loaded[nloaded].path, sizeof loaded[nloaded].path, "%s", name);
    nloaded++;
    return slot;
fail:;
    int err = errno;
    free(file);
    return ui__fail("ui_font_load", err, "%s: %s", name, strerror(err));
}

bool ui__font_cell(int slot, int *cell_w, int *cell_h)
{
    if (slot >= 0 && slot <= 4) {
        *cell_w = builtin[slot].w;
        *cell_h = builtin[slot].h;
        return true;
    }
    int i = find_loaded(slot);
    if (i < 0)
        return false;
    *cell_w = loaded[i].w;
    *cell_h = loaded[i].h;
    return true;
}

int ui_font_cell(int slot, int *cell_w, int *cell_h)
{
    int w, h;
    if (!ui__font_cell(slot, &w, &h))
        return ui__fail("ui_font_cell", EINVAL, "slot %d is not a built-in or loaded font", slot);
    if (cell_w != NULL)
        *cell_w = w;
    if (cell_h != NULL)
        *cell_h = h;
    return 0;
}

// After a mode switch the card's font slots are empty: upload them again.
void ui__font_lost(void)
{
    for (int i = 0; i < nloaded; i++)
        if (uib_upload(loaded[i].slot, loaded[i].bytes, loaded[i].n) < 0)
            ui__fail("ui__font_lost", errno, "%s: %s", loaded[i].path, strerror(errno));
}

// ui_exit: the slots go with the connection.
void ui__font_reset(void)
{
    for (int i = 0; i < nloaded; i++)
        free(loaded[i].bytes);
    nloaded = 0;
    memset(loaded, 0, sizeof loaded);
}

// ---- Names for lists -------------------------------------------------------------

// "10x20" at the end of s (length len) after a '-': its start, or -1.
static int size_suffix(const char *s, size_t len)
{
    size_t i = len;
    while (i > 0 && isdigit((unsigned char)s[i - 1]))
        i--;
    if (i == len || i == 0 || s[i - 1] != 'x')
        return -1;
    i--;
    size_t j = i;
    while (j > 0 && isdigit((unsigned char)s[j - 1]))
        j--;
    if (j == i || j < 2 || s[j - 1] != '-')
        return -1;
    return (int)j;
}

int ui_font_display_name(const char *name, char *out, size_t n)
{
    if (name == NULL || out == NULL || n == 0)
        return ui__fail("ui_font_display_name", EINVAL, "no name or no room");
    char text[UI_FONT_NAME_MAX + 16];
    int b = builtin_number(name);
    if (b >= 0) {
        snprintf(text, sizeof text, "%s %dx%d", builtin[b].name, builtin[b].w, builtin[b].h);
    } else {
        const char *base = strrchr(name, '/');
        base = base != NULL ? base + 1 : name;
        size_t len = strlen(base);
        if (len > 4 && strcmp(base + len - 4, ".fvf") == 0)
            len -= 4;
        char stem[UI_FONT_NAME_MAX];
        snprintf(stem, sizeof stem, "%.*s", (int)len, base);
        int cut = size_suffix(stem, strlen(stem));
        if (cut >= 0) {
            stem[cut - 1] = ' ';   // "terminus-10x20" -> "terminus 10x20"
            snprintf(text, sizeof text, "%s", stem);
        } else {
            // No size in the name: read it from the file when it is there.
            uint8_t head[FVF_HEADER], w, h;
            FILE *f = name[0] == '/' ? fopen(name, "rb") : NULL;
            size_t got = f != NULL ? fread(head, 1, sizeof head, f) : 0;
            if (f != NULL)
                fclose(f);
            if (got == sizeof head && head[0] == 'F' && head[1] == 'F' && (w = head[4]) && (h = head[5]))
                snprintf(text, sizeof text, "%s %dx%d", stem, w, h);
            else
                snprintf(text, sizeof text, "%s", stem);
        }
        text[0] = (char)toupper((unsigned char)text[0]);
    }
    snprintf(out, n, "%s", text);
    return 0;
}

static int by_name(const void *a, const void *b)
{
    return strcmp(a, b);
}

// Appends dir's *.fvf paths, sorted, to names[*count]; stops at max.
static void add_dir(const char *dir, char (*names)[UI_FONT_NAME_MAX], int *count, int max)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return;
    int first = *count;
    struct dirent *e;
    while (*count < max && (e = readdir(d)) != NULL) {
        size_t len = strlen(e->d_name);
        if (len <= 4 || strcmp(e->d_name + len - 4, ".fvf") != 0)
            continue;
        if (snprintf(names[*count], UI_FONT_NAME_MAX, "%s/%s", dir, e->d_name) >= UI_FONT_NAME_MAX)
            continue;
        (*count)++;
    }
    closedir(d);
    qsort(names[first], (size_t)(*count - first), UI_FONT_NAME_MAX, by_name);
}

int ui_font_list(char (*names)[UI_FONT_NAME_MAX], int max)
{
    int count = 0;
    for (int i = 0; i < 5 && count < max; i++)
        snprintf(names[count++], UI_FONT_NAME_MAX, "%d", i);
    add_dir("/sys/fonts", names, &count, max);
    add_dir("/sd/fonts", names, &count, max);
    return count;
}

// The widget's font from a theme's font name; a font that fails to load (already logged by
// ui_font_load) leaves the widget on the built-in font 0.
void ui__theme_font(ui_widget *w, const char *name)
{
    int slot = ui_font_load(name);
    ui_widget_set_font(w, slot >= 0 ? slot : 0);
}
