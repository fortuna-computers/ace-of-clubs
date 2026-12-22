// fontsmoke: smoke test for FVF font files in the window manager (task 18.5.2a). By hand,
// not in the battery. `fontsmoke [FILE.fvf ...]` (default: the fonts in /sys/fonts) opens a
// window, uploads each file to a font slot (wm_font_alloc + wm_upload), and draws a line of
// sample text in each slot, with built-in tiny5 and fortuna above for comparison.
// Prints the slot, the cell size from the file's header and the upload's result.
// A key press or the close box ends it and frees the slots.
#include <errno.h>
#include <fortuna_client.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wm_client.h>

WM_GUI_PROGRAM();

#define MAX_FONTS 8
#define SAMPLE "The quick brown fox jumps over 0123456789 {}[]() <> áéíóú ç ñ ü"
#define PUNCT "\"quoted\" “double” ‘single’ – — … • € ™ → ≤ Ω Ж ─│┌┐"

typedef struct {
    const char *path;
    int slot;
    int cw, ch;
} loaded;

static loaded fonts[MAX_FONTS];
static int nfonts;

// Reads the file whole; NULL and errno on failure.
static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    size_t cap = 0, len = 0;
    uint8_t *buf = NULL;
    for (;;) {
        if (len + 4096 > cap) {
            cap = cap ? cap * 2 : 8192;
            uint8_t *nb = realloc(buf, cap);
            if (nb == NULL) {
                free(buf);
                fclose(f);
                errno = ENOMEM;
                return NULL;
            }
            buf = nb;
        }
        size_t got = fread(buf + len, 1, cap - len, f);
        if (got == 0)
            break;
        len += got;
    }
    fclose(f);
    *n = len;
    return buf;
}

static void load(const char *path)
{
    size_t n = 0;
    uint8_t *file = slurp(path, &n);
    if (file == NULL) {
        printf("fontsmoke: %s: %s\n", path, strerror(errno));
        return;
    }
    if (n < 6 || file[0] != 'F' || file[1] != 'F') {
        printf("fontsmoke: %s: not an FVF file\n", path);
        free(file);
        return;
    }
    int slot = wm_font_alloc();
    if (slot < 0) {
        printf("fontsmoke: %s: no font slot: %s\n", path, strerror(errno));
        free(file);
        return;
    }
    int rc = wm_upload(slot, file, n);
    printf("fontsmoke: %s: %zu bytes, cell %dx%d, slot %d, upload %s\n", path, n, file[4], file[5],
           slot, rc == 0 ? "ok" : strerror(errno));
    free(file);
    if (rc < 0) {
        wm_font_free(slot);
        return;
    }
    fonts[nfonts++] = (loaded){ path, slot, 0, 0 };
}

static void line(uint8_t *buf, size_t *len, size_t cap, int *y, int font, int ch, const char *label,
                 const char *sample)
{
    char text[160];
    snprintf(text, sizeof text, "%s: %s", label, sample);
    int k = fc_text(buf + *len, cap - *len, 4, (int16_t)*y, (uint16_t)font, 0, FC_TRANSPARENT,
                    text, (uint16_t)strlen(text));
    if (k > 0)
        *len += (size_t)k;
    *y += ch + 4;
}

static void redraw(int win)
{
    uint8_t buf[2048];
    size_t len = 0;
    int k = fc_clear(buf, sizeof buf, 7);
    if (k > 0)
        len += (size_t)k;
    int y = 4;
    line(buf, &len, sizeof buf, &y, FC_FONT_TINY5, 9, "tiny5 6x9 (built in)", SAMPLE);
    line(buf, &len, sizeof buf, &y, FC_FONT_FORTUNA, 14, "fortuna 7x14 (built in)", SAMPLE);
    for (int i = 0; i < nfonts; i++) {
        const char *base = strrchr(fonts[i].path, '/');
        line(buf, &len, sizeof buf, &y, fonts[i].slot, fonts[i].ch, base ? base + 1 : fonts[i].path, SAMPLE);
        line(buf, &len, sizeof buf, &y, fonts[i].slot, fonts[i].ch, "", PUNCT);
    }
    wm_draw(win, buf, len);
}

int main(int argc, char **argv)
{
    if (wm_connect() < 0) {
        fprintf(stderr, "fontsmoke: can't reach the window manager: %s\n", strerror(errno));
        return 1;
    }
    if (argc > 1) {
        for (int i = 1; i < argc && nfonts < MAX_FONTS; i++)
            load(argv[i]);
    } else {
        static const char *const defaults[] = { "/sys/fonts/fixed-6x10.fvf",
                                                "/sys/fonts/terminus-6x12.fvf",
                                                "/sys/fonts/terminus-10x20.fvf" };
        for (size_t i = 0; i < sizeof defaults / sizeof defaults[0]; i++)
            load(defaults[i]);
    }
    // The cell height for the line spacing, read again from the files' headers.
    for (int i = 0; i < nfonts; i++) {
        FILE *f = fopen(fonts[i].path, "rb");
        uint8_t h[6];
        fonts[i].ch = f != NULL && fread(h, 1, 6, f) == 6 ? h[5] : 14;
        if (f != NULL)
            fclose(f);
    }
    wm_window_spec spec = { .x = WM_PLACE_AUTO, .y = WM_PLACE_AUTO, .w = 560, .h = 210,
                            .background = 7, .title = "fontsmoke" };
    int win = wm_window_create(&spec);
    if (win < 0) {
        fprintf(stderr, "fontsmoke: window: %s\n", strerror(errno));
        return 1;
    }
    wm_event ev;
    while (wm_event_next(&ev, -1) == 1) {
        if (ev.type == WM_EV_CLOSE_REQUESTED)
            break;
        if (ev.type == WM_EV_CARD && ev.card.type == FC_EV_KEYBOARD && ev.card.pressed)
            break;
        if (ev.type == WM_EV_LOST) {
            for (int i = 0; i < nfonts; i++) {
                size_t n = 0;
                uint8_t *file = slurp(fonts[i].path, &n);
                if (file != NULL) {
                    wm_upload(fonts[i].slot, file, n);
                    free(file);
                }
            }
        }
        redraw(win);
    }
    for (int i = 0; i < nfonts; i++)
        wm_font_free(fonts[i].slot);
    wm_window_destroy(win);
    wm_disconnect();
    return 0;
}
