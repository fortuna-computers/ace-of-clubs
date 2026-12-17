// wm_dialog_size.c's rules and the embedded About card (task 9.19).
#include "wm_dialog_size.h"
#include "art/about_card.h"

#include <stdio.h>

static int failed;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while (0)

enum { FW = 8, ROW = 20, PAD = 8 };

static wm_dialog_in base(int chars, int lines)
{
    return (wm_dialog_in){ .font_w = FW, .row_h = ROW, .chars = chars, .lines = lines, .pad = PAD };
}

static void test_no_image(void)
{
    wm_dialog_out o;
    wm_dialog_in in = base(10, 3);
    wm_dialog_size(&in, &o);
    CHECK(o.w == 10 * FW + 2 * PAD && o.h == PAD + 3 * ROW + PAD);
    CHECK(o.text_x == PAD && o.text_y == PAD);

    in.title_w = 200;    // a title wider than the text
    wm_dialog_size(&in, &o);
    CHECK(o.w == 200);

    in.title_w = 0;
    in.buttons_w = 150;  // buttons: room for them, and a row below the text
    in.buttons_h = 30;
    wm_dialog_size(&in, &o);
    CHECK(o.w == 150 && o.h == PAD + 3 * ROW + PAD + 30);
    CHECK(o.text_x == PAD && o.text_y == PAD);
}

static void test_image(void)
{
    wm_dialog_out o;
    wm_dialog_in in = base(20, 4);
    in.image_w = 72;
    in.image_h = 104;
    wm_dialog_size(&in, &o);   // 4 rows = 80 < 104: the image sets the height
    CHECK(o.h == PAD + 104 + PAD);
    CHECK(o.text_x == PAD + 72 + PAD);
    CHECK(o.text_y == PAD + (104 - 4 * ROW) / 2);
    CHECK(o.w == o.text_x + 20 * FW + PAD);

    in.image_h = 30;           // a short image: the text sets the height
    wm_dialog_size(&in, &o);
    CHECK(o.h == PAD + 4 * ROW + PAD && o.text_y == PAD);
}

// The width About reaches (default font 7x14, the URL is the longest line):
// it fits the 640-wide modes, not the 424- and 320-wide ones (task 9.19 asks
// Andre; the dialog is not clipped by code).
static void test_about_width(void)
{
    wm_dialog_in in = base(49, 4);
    in.font_w = 7;
    in.row_h = 14 + 4;
    in.image_w = 72;
    in.image_h = 105;
    in.title_w = 18 * 7 + 18 + 2 * PAD;
    wm_dialog_out o;
    wm_dialog_size(&in, &o);
    printf("About client width: %d px (frame not counted)\n", o.w);
    CHECK(o.w + 2 * 4 <= 640);
}

static void test_card(void)
{
    CHECK(about_card_fvb[0] == 'F' && about_card_fvb[1] == 'B' && about_card_fvb[2] == 1);
    int w = about_card_fvb[3] | about_card_fvb[4] << 8;
    int h = about_card_fvb[5] | about_card_fvb[6] << 8;
    CHECK(w == 72 && h == 105);
    CHECK(about_card_fvb[7] == 1);                    // transparent color set
    CHECK(about_card_fvb[8] == 0 || about_card_fvb[8] == 1);   // raw or RLE
    if (about_card_fvb[8] == 0)
        CHECK(about_card_fvb_len == 9u + (unsigned)((w + 1) / 2 * h));
    else
        CHECK(about_card_fvb_len > 9 && about_card_fvb_len < 9u + (unsigned)((w + 1) / 2 * h));
}

int main(void)
{
    test_no_image();
    test_image();
    test_about_width();
    test_card();
    if (failed == 0)
        printf("test_wm_dialog: ok\n");
    return failed != 0;
}
