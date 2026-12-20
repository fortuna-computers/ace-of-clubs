// Host test of the CHIP-8 front end's pure parts: the screen diff and the key table.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "chip8_cpu.h"
#include "chip8_keys.h"
#include "chip8_screen.h"

typedef struct { int x, y, w, h, color; } rec;
static rec got[8192];
static int ngot;

static void collect(int x, int y, int w, int h, uint8_t color, void *u)
{
    (void)u;
    got[ngot++] = (rec){ x, y, w, h, color };
}

static const uint8_t colors[4] = { 0, 15, 10, 8 };
static uint8_t screen[CH8_H][CH8_W];
static ch8s_state st;

static int diff(const ch8s_layout *l)
{
    ngot = 0;
    return ch8s_diff(&st, &screen[0][0], CH8_W, l, colors, collect, NULL);
}

static void test_persist(void)
{
    static uint8_t cur[CH8_H][CH8_W], out[CH8_H][CH8_W];
    ch8s_forget(&st);
    memset(cur, 0, sizeof cur);
    cur[2][3] = 1;
    ch8s_persist(&st, &out[0][0], &cur[0][0], sizeof cur);
    assert(out[2][3] == 1);
    cur[2][3] = 0;                              // turned off: still shown for one frame
    cur[2][4] = 2;
    ch8s_persist(&st, &out[0][0], &cur[0][0], sizeof cur);
    assert(out[2][3] == 1 && out[2][4] == 2);
    ch8s_persist(&st, &out[0][0], &cur[0][0], sizeof cur);
    assert(out[2][3] == 0 && out[2][4] == 2);   // gone on the next one
    cur[2][4] = 0;
    ch8s_forget(&st);                           // a reset forgets the old frame
    ch8s_persist(&st, &out[0][0], &cur[0][0], sizeof cur);
    assert(out[2][4] == 0);
}

static void test_layouts(void)
{
    ch8s_layout a = ch8s_layout_for(CH8_CHIP8), b = ch8s_layout_for(CH8_XOCHIP);
    assert(a.w * a.scale == 320 && a.h * a.scale == 160 && a.step == 2);
    assert(b.w * b.scale == 256 && b.h * b.scale == 128 && b.step == 1);
    assert(a.oy + a.h * a.scale <= 228 && b.oy + b.h * b.scale <= 228);
    assert(b.ox + b.w * b.scale <= 320);
}

static void test_diff(void)
{
    ch8s_layout l = ch8s_layout_for(CH8_SCHIP);
    ch8s_forget(&st);
    memset(screen, 0, sizeof screen);
    assert(diff(&l) == l.h);                    // first frame: one black run per row
    assert(got[0].w == 256 && got[0].color == 0 && got[0].x == l.ox);
    assert(diff(&l) == l.h);                    // the second too: the other buffer is still unknown
    assert(diff(&l) == 0 && diff(&l) == 0);     // nothing changed
    screen[3][10] = 1;
    assert(diff(&l) == 1);                      // one pixel: one rect, at the right place and scale
    assert(got[0].x == l.ox + 20 && got[0].y == l.oy + 6 && got[0].w == 2 && got[0].h == 2 && got[0].color == 15);
    assert(diff(&l) == 1);                      // drawn again: the hidden buffer may hold the older frame
    assert(diff(&l) == 0);
    screen[3][11] = 1;                          // a run grows: only the new pixel... and the old one is settled
    assert(diff(&l) == 1 && got[0].x == l.ox + 22);
    diff(&l); diff(&l);
    screen[3][12] = 3;                          // mixed colors split
    screen[3][13] = 3;
    screen[3][14] = 1;
    assert(diff(&l) == 2);
    assert(got[0].color == 8 && got[0].w == 4 && got[1].color == 15 && got[1].w == 2);
    diff(&l); diff(&l);
    memset(screen, 1, sizeof screen);           // a full screen: a rect per row
    assert(diff(&l) == l.h + 2 && got[0].w == 256);   // row 3 splits around its 3 pixels already on the card
    diff(&l);
    memset(screen, 0, sizeof screen);           // cleared: one per row again
    assert(diff(&l) == l.h);
    diff(&l);
    assert(diff(&l) == 0);
    ch8s_forget(&st);
    assert(diff(&l) == l.h);                    // forget redraws everything
}

static void test_chip8_sampling(void)
{
    ch8s_layout l = ch8s_layout_for(CH8_CHIP8);
    ch8s_forget(&st);
    memset(screen, 0, sizeof screen);
    diff(&l); diff(&l);
    screen[2][4] = screen[2][5] = screen[3][4] = screen[3][5] = 1;   // logical pixel (2, 1), doubled
    screen[1][0] = 1;                                                // an odd row: not sampled
    assert(diff(&l) == 1);
    assert(got[0].x == 10 && got[0].y == l.oy + 5 && got[0].w == 5 && got[0].h == 5);
}

static void test_keys(void)
{
    bool seen[16] = { false };
    int count = 0;
    for (int hid = 0; hid < 256; hid++) {
        int k = ch8k_pad((uint8_t)hid);
        if (k >= 0) {
            assert(k < 16 && !seen[k]);
            seen[k] = true;
            count++;
        }
    }
    assert(count == 16);
    assert(ch8k_pad(0x1E) == 1 && ch8k_pad(0x21) == 0xC);   // '1' -> 1, '4' -> C
    assert(ch8k_pad(0x14) == 4 && ch8k_pad(0x15) == 0xD);   // Q -> 4, R -> D
    assert(ch8k_pad(0x1B) == 0 && ch8k_pad(0x19) == 0xF);   // X -> 0, V -> F
    assert(ch8k_pad(0x28) == -1);
    for (int k = 0; k < 16; k++)                         // the label is the key ch8k_pad maps back
        assert(ch8k_pad((uint8_t)(ch8k_pc_char(k) >= '1' && ch8k_pc_char(k) <= '9' ?
                                  0x1E + ch8k_pc_char(k) - '1' : 0x04 + ch8k_pc_char(k) - 'A')) == k);
    assert(ch8k_pc_char(16) == '?');
}

static void test_help_rows(void)
{
    char r[64];
    assert(ch8k_help_row(0, r, sizeof r) > 0 && strcmp(r, "1=1   2=2   3=3   C=4") == 0);
    ch8k_help_row(1, r, sizeof r);
    assert(strcmp(r, "4=Q   5=W   6=E   D=R") == 0);
    ch8k_help_row(2, r, sizeof r);
    assert(strcmp(r, "7=A   8=S   9=D   E=F") == 0);
    ch8k_help_row(3, r, sizeof r);
    assert(strcmp(r, "A=Z   0=X   B=C   F=V") == 0);
    assert(ch8k_help_row(4, r, sizeof r) == 0 && r[0] == '\0');
}

int main(void)
{
    test_layouts();
    test_persist();
    test_diff();
    test_chip8_sampling();
    test_keys();
    test_help_rows();
    printf("test_chip8_screen: ok\n");
    return 0;
}
