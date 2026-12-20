#include "weather_icons_art.h"

#include <math.h>
#include <string.h>

// Palette indices (the card's 16 colors, doc/developer/formats.md).
#define C_NONE 0
#define C_INK 1         // blue: the digits
#define C_SKY 7         // cyan: drizzle, snow, fog
#define C_RAIN 3
#define C_CLOUD 15      // white
#define C_EDGE 1
#define C_SUN 14        // yellow
#define C_RAY 12        // orange

typedef struct { int w, h; uint8_t px[32 * 32]; } canvas;

// Shapes are in a 32x32 unit grid, whatever the image size; a pixel is set when its center is inside.
static double unit(int p, int size) { return (p + 0.5) * 32.0 / size; }

static void disc(canvas *c, double cx, double cy, double r, int col)
{
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            double dx = unit(x, c->w) - cx, dy = unit(y, c->h) - cy;
            if (dx * dx + dy * dy <= r * r)
                c->px[y * c->w + x] = (uint8_t)col;
        }
}

static void box(canvas *c, double x0, double y0, double x1, double y1, int col)
{
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            double ux = unit(x, c->w), uy = unit(y, c->h);
            if (ux >= x0 && ux <= x1 && uy >= y0 && uy <= y1)
                c->px[y * c->w + x] = (uint8_t)col;
        }
}

// A line of thickness t (units) from (x0,y0) to (x1,y1).
static void line(canvas *c, double x0, double y0, double x1, double y1, double t, int col)
{
    double dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            double px = unit(x, c->w) - x0, py = unit(y, c->h) - y0;
            double k = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
            k = k < 0 ? 0 : k > 1 ? 1 : k;
            double ex = px - k * dx, ey = py - k * dy;
            if (ex * ex + ey * ey <= t * t / 4)
                c->px[y * c->w + x] = (uint8_t)col;
        }
}

// A cloud of three discs on a flat base, edge first and fill over it.
static void cloud(canvas *c, double dx, double dy, int fill)
{
    for (int pass = 0; pass < 2; pass++) {
        double g = pass == 0 ? 1.3 : 0;
        int col = pass == 0 ? C_EDGE : fill;
        disc(c, 9 + dx, 20 + dy, 5 + g, col);
        disc(c, 16 + dx, 15 + dy, 7.5 + g, col);
        disc(c, 23 + dx, 20 + dy, 5 + g, col);
        box(c, 9 + dx, 18 + dy, 23 + dx, 25 + dy + g, col);
    }
}

static void sun(canvas *c, double cx, double cy, double r, bool rays)
{
    if (rays)
        for (int i = 0; i < 8; i++) {
            double a = i * M_PI / 4, ca = cos(a), sa = sin(a);
            line(c, cx + ca * (r + 2), cy + sa * (r + 2), cx + ca * (r + 5), cy + sa * (r + 5), 1.6, C_RAY);
        }
    disc(c, cx, cy, r, C_SUN);
}

static void moon(canvas *c, double cx, double cy, double r)
{
    disc(c, cx, cy, r, C_SUN);
    disc(c, cx + r * 0.6, cy - r * 0.4, r * 0.85, C_NONE);     // the bite
}

static void drops(canvas *c, int n, int col)
{
    for (int i = 0; i < n; i++) {
        double x = 9 + i * (n == 3 ? 7 : 4.6);
        line(c, x + 1.5, 23, x - 0.5, 29, 2, col);
    }
}

static void flakes(canvas *c, int n, int col)
{
    for (int i = 0; i < n; i++) {
        double x = 9 + i * (n == 3 ? 7 : 4.6), y = 26.5;
        line(c, x - 2, y, x + 2, y, 1.4, col);
        line(c, x, y - 2, x, y + 2, 1.4, col);
    }
}

bool wx_art_has_night(wx_kind k) { return k == WX_CLEAR || k == WX_PARTLY; }

static void draw_kind(canvas *c, wx_kind k, bool day)
{
    switch (k) {
    case WX_CLEAR:
        if (day)
            sun(c, 16, 16, 7, true);
        else
            moon(c, 16, 16, 10);
        break;
    case WX_PARTLY:
        if (day)
            sun(c, 21, 11, 5, true);
        else
            moon(c, 21, 11, 7);
        cloud(c, -2, 4, C_CLOUD);
        break;
    case WX_CLOUDY: cloud(c, 0, 1, C_CLOUD); break;
    case WX_FOG:
        cloud(c, 0, -5, C_CLOUD);
        line(c, 5, 23, 27, 23, 2, C_SKY);
        line(c, 8, 28, 24, 28, 2, C_SKY);
        break;
    case WX_DRIZZLE:
        cloud(c, 0, -5, C_CLOUD);
        drops(c, 3, C_SKY);
        break;
    case WX_RAIN:
        cloud(c, 0, -5, C_CLOUD);
        drops(c, 4, C_RAIN);
        break;
    case WX_FREEZING:
        cloud(c, 0, -5, C_CLOUD);
        drops(c, 2, C_RAIN);
        flakes(c, 2, C_SKY);
        break;
    case WX_SNOW:
        cloud(c, 0, -5, C_CLOUD);
        flakes(c, 4, C_SKY);
        break;
    case WX_SHOWERS:
        sun(c, 24, 7, 3.5, false);
        cloud(c, -2, -3, C_CLOUD);
        drops(c, 3, C_RAIN);
        break;
    case WX_STORM:
        cloud(c, 0, -5, C_CLOUD);
        line(c, 18, 20, 13, 26, 2.2, C_SUN);
        line(c, 13, 26, 18, 26, 2.2, C_SUN);
        line(c, 18, 26, 14, 31, 2.2, C_SUN);
        break;
    default: break;
    }
}

// The canvas as an uncompressed FVB image, color 0 transparent.
static int to_fvb(const canvas *c, uint8_t *out, size_t n)
{
    int stride = (c->w + 1) / 2;
    size_t len = 9 + (size_t)stride * c->h;
    if (n < len)
        return -1;
    memset(out, 0, len);
    out[0] = 'F'; out[1] = 'B'; out[2] = 1;
    out[3] = (uint8_t)c->w; out[5] = (uint8_t)c->h;
    out[7] = 0;                         // transparent index
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            uint8_t v = c->px[y * c->w + x] & 15;
            out[9 + y * stride + x / 2] |= (uint8_t)(x % 2 == 0 ? v << 4 : v);
        }
    return (int)len;
}

int wx_art_icon(wx_kind k, bool day, int size, uint8_t *out, size_t n)
{
    if ((unsigned)k >= WX_KIND_COUNT || (size != 16 && size != 32))
        return -1;
    canvas c = { .w = size, .h = size };
    draw_kind(&c, k, day || !wx_art_has_night(k));
    return to_fvb(&c, out, n);
}

// Seven segments a-g on a 16x24 glyph (units are pixels here, so the canvas is not scaled).
static const uint8_t SEG[10] = {      // bits: a top, b top right, c bottom right, d bottom, e bottom left, f top left, g middle
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
};

static void pix_box(canvas *c, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            c->px[y * c->w + x] = C_INK;
}

int wx_art_digit(int ch, uint8_t *out, size_t n)
{
    canvas c = { .w = WX_DIGIT_W, .h = WX_DIGIT_H };
    if (ch >= '0' && ch <= '9') {
        uint8_t s = SEG[ch - '0'];
        if (s & 1) pix_box(&c, 2, 0, 13, 2);
        if (s & 2) pix_box(&c, 12, 1, 14, 11);
        if (s & 4) pix_box(&c, 12, 12, 14, 22);
        if (s & 8) pix_box(&c, 2, 21, 13, 23);
        if (s & 16) pix_box(&c, 1, 12, 3, 22);
        if (s & 32) pix_box(&c, 1, 1, 3, 11);
        if (s & 64) pix_box(&c, 2, 10, 13, 13);
    } else if (ch == '-') {
        pix_box(&c, 3, 10, 12, 13);
    } else if (ch == 0xB0) {            // the degree sign: a ring in the top corner
        for (int y = 0; y < 9; y++)
            for (int x = 3; x < 12; x++) {
                int dx = 2 * x - 14, dy = 2 * y - 8;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 64 && d2 >= 25)
                    c.px[y * c.w + x] = C_INK;
            }
    } else {
        return -1;
    }
    return to_fvb(&c, out, n);
}
