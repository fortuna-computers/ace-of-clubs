#include "zmap.h"

#include <string.h>

#include "zscreen_text.h"

// USB HID usage codes (the ones used here; sdk/ui/ui_hid.h has a few of them)
#define K_ENTER 0x28
#define K_ESC 0x29
#define K_BACKSPACE 0x2A
#define K_F1 0x3A
#define K_F12 0x45
#define K_HOME 0x4A
#define K_DELETE 0x4C
#define K_END 0x4D
#define K_RIGHT 0x4F
#define K_LEFT 0x50
#define K_DOWN 0x51
#define K_UP 0x52
#define K_KP_ENTER 0x58
#define K_KP_1 0x59
#define K_KP_0 0x62

#define MOD_SHIFT 0x01
#define MOD_CTRL 0x02
#define MOD_ALT 0x04
#define MOD_SUPER 0x08

int zm_key(int hid, unsigned mods, uint32_t ch)
{
    if (mods & (MOD_CTRL | MOD_ALT | MOD_SUPER))
        return 0;
    switch (hid) {
    case K_ENTER: case K_KP_ENTER: return ZM_RETURN;
    case K_ESC: return ZM_ESCAPE;
    case K_BACKSPACE: return ZM_BACKSPACE;
    case K_UP: return ZM_ARROW_UP;
    case K_DOWN: return ZM_ARROW_DOWN;
    case K_LEFT: return ZM_ARROW_LEFT;
    case K_RIGHT: return ZM_ARROW_RIGHT;
    case K_HOME: return ZM_HOME;
    case K_END: return ZM_END;
    case K_DELETE: return ZM_DELETE;
    }
    if (hid >= K_F1 && hid <= K_F12)
        return ZM_FKEY_F1 + (hid - K_F1);
    if (ch >= 32 && ch != 127 && !(ch >= 0x80 && ch < 0xa0) && ch <= 0xffff)
        return (int)ch;
    if (ch == 0 && hid >= K_KP_1 && hid <= K_KP_0)      // KP 1-9 then KP 0
        return ZM_NUMPAD_0 + (hid == K_KP_0 ? 0 : hid - K_KP_1 + 1);
    return 0;
}

// ---- Colors ------------------------------------------------------------------------------------

// Z colors 2-9: black, red, green, yellow, blue, magenta, cyan, white.
static const uint8_t Z_TO_CARD[8] = { 0, 8, 6, 14, 1, 9, 7, 15 };
// The card's own RGB for each of them (sdk/ace.pal), for the nearest-color search.
static const uint8_t Z_RGB[8][3] = {
    {0, 0, 0}, {255, 0, 0}, {0, 218, 0}, {255, 234, 64},
    {0, 0, 194}, {255, 0, 194}, {0, 218, 194}, {250, 250, 250},
};

int zm_color(int zcolor)
{
    if (zcolor < 2 || zcolor > 9)
        return ZM_DEFAULT_COLOR;
    return Z_TO_CARD[zcolor - 2];
}

int zm_from_true(unsigned rgb15)
{
    int r = (int)(rgb15 & 31) * 255 / 31, g = (int)((rgb15 >> 5) & 31) * 255 / 31;
    int b = (int)((rgb15 >> 10) & 31) * 255 / 31;
    int best = 2, bestd = 1 << 30;
    for (int i = 0; i < 8; i++) {
        int dr = r - Z_RGB[i][0], dg = g - Z_RGB[i][1], db = b - Z_RGB[i][2];
        int d = dr * dr + dg * dg + db * db;
        if (d < bestd) {
            bestd = d;
            best = i + 2;
        }
    }
    return best;
}

unsigned zm_to_true(int zcolor)
{
    if (zcolor < 2 || zcolor > 9)
        zcolor = zcolor == 1 ? 9 : 2;       // default: white; unknown: black
    const uint8_t *c = Z_RGB[zcolor - 2];
    return (unsigned)(c[0] * 31 / 255) | (unsigned)(c[1] * 31 / 255) << 5 | (unsigned)(c[2] * 31 / 255) << 10;
}

// ---- The input line ----------------------------------------------------------------------------

void zl_begin(zline *l, const uint16_t *init, int n, int max, int fixed)
{
    if (max < 1 || max > ZL_MAX)
        max = ZL_MAX;
    if (n < 0)
        n = 0;
    if (n > max)
        n = max;
    l->max = max;
    for (int i = 0; i < n; i++)
        l->text[i] = init[i];
    l->len = l->caret = n;
    l->text[n] = 0;
    l->fixed = fixed < 0 ? 0 : fixed > n ? n : fixed;
    l->browse = l->nhist;
}

static void load(zline *l, const uint16_t *s, int n)
{
    int room = l->max - l->fixed;
    if (n > room)
        n = room;
    memcpy(l->text + l->fixed, s, (size_t)n * sizeof *s);
    l->len = l->caret = l->fixed + n;
    l->text[l->len] = 0;
}

int zl_key(zline *l, int key)
{
    switch (key) {
    case ZM_BACKSPACE:
        if (l->caret > l->fixed) {
            memmove(l->text + l->caret - 1, l->text + l->caret, (size_t)(l->len - l->caret + 1) * sizeof *l->text);
            l->caret--;
            l->len--;
        }
        return 1;
    case ZM_DELETE:
        if (l->caret < l->len) {
            memmove(l->text + l->caret, l->text + l->caret + 1, (size_t)(l->len - l->caret) * sizeof *l->text);
            l->len--;
        }
        return 1;
    case ZM_ARROW_LEFT:
        if (l->caret > l->fixed)
            l->caret--;
        return 1;
    case ZM_ARROW_RIGHT:
        if (l->caret < l->len)
            l->caret++;
        return 1;
    case ZM_HOME:
        l->caret = l->fixed;
        return 1;
    case ZM_END:
        l->caret = l->len;
        return 1;
    case ZM_ARROW_UP:
        if (l->browse > 0) {
            l->browse--;
            load(l, l->hist[l->browse], l->hlen[l->browse]);
        }
        return 1;
    case ZM_ARROW_DOWN:
        if (l->browse < l->nhist) {
            l->browse++;
            if (l->browse < l->nhist)
                load(l, l->hist[l->browse], l->hlen[l->browse]);
            else
                load(l, l->text, 0);
        }
        return 1;
    }
    if (key >= 32 && key <= 0xffff && key != 127 && !(key >= 0x80 && key < 0xa0)) {
        if (l->len < l->max) {
            memmove(l->text + l->caret + 1, l->text + l->caret, (size_t)(l->len - l->caret + 1) * sizeof *l->text);
            l->text[l->caret++] = (uint16_t)key;
            l->len++;
        }
        return 1;
    }
    return 0;
}

void zl_remember(zline *l)
{
    int n = l->len - l->fixed;
    if (n <= 0)
        return;
    const uint16_t *s = l->text + l->fixed;
    if (l->nhist > 0 && l->hlen[l->nhist - 1] == n && memcmp(l->hist[l->nhist - 1], s, (size_t)n * sizeof *s) == 0) {
        l->browse = l->nhist;
        return;
    }
    if (l->nhist == ZL_HISTORY) {
        memmove(l->hist[0], l->hist[1], sizeof l->hist[0] * (ZL_HISTORY - 1));
        memmove(l->hlen, l->hlen + 1, sizeof l->hlen[0] * (ZL_HISTORY - 1));
        l->nhist--;
    }
    memcpy(l->hist[l->nhist], s, (size_t)n * sizeof *s);
    l->hlen[l->nhist++] = n;
    l->browse = l->nhist;
}

int zl_utf8(const zline *l, char *out, size_t size, int *caret)
{
    size_t o = 0;
    if (caret)
        *caret = 0;
    if (size == 0)
        return 0;
    for (int i = l->fixed; i < l->len; i++) {
        char b[5];
        int n = zt_utf8_encode(l->text[i], b);
        if (o + (size_t)n + 1 > size)
            break;
        if (i == l->caret && caret)
            *caret = (int)o;
        memcpy(out + o, b, (size_t)n);
        o += (size_t)n;
    }
    if (caret && l->caret >= l->len)
        *caret = (int)o;
    out[o] = '\0';
    return (int)o;
}

// ---- Save file names ---------------------------------------------------------------------------

int zm_save_path(char *out, size_t size, const char *home, const char *story, const char *ext)
{
    const char *base = strrchr(story, '/');
    base = base ? base + 1 : story;
    size_t n = strlen(base);
    const char *dot = strrchr(base, '.');
    if (dot && dot != base)
        n = (size_t)(dot - base);
    if (home == NULL || home[0] == '\0')
        home = "/sd";
    size_t hl = strlen(home);
    while (hl > 0 && home[hl - 1] == '/')
        hl--;
    size_t need = hl + strlen("/zsaves/") + n + strlen(ext) + 1;
    if (need > size)
        return -1;
    memcpy(out, home, hl);
    memcpy(out + hl, "/zsaves/", 8);
    memcpy(out + hl + 8, base, n);
    strcpy(out + hl + 8 + n, ext);
    return 0;
}
