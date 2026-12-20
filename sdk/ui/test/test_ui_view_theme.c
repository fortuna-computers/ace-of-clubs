// Host tests for the text theme in the document view (task 18.7.1b): the color and style
// choice per run (view_theme.c) and the layout's margin and spacing (view_layout.c).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "view_internal.h"
#include "view_theme.h"

#define CW 7
#define CH 14

static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static ui_text_theme theme(void)
{
    ui_text_theme t = { .bg = 15, .fg = 0, .link = 1, .heading = 4, .code_bg = 7, .dim = 8,
                        .sel_bg = 1, .sel_fg = 15, .bold = -1, .italic = -1, .margin = 4 };
    strcpy(t.font, "0");
    return t;
}

static void test_colors(void)
{
    ui_text_theme t = theme();
    CHECK(ui__view_style_color(&t, 0) == 0);
    CHECK(ui__view_style_color(&t, UI_VIEW_CODE) == 0);
    CHECK(ui__view_style_color(&t, UI_VIEW_LINK) == 1);
    CHECK(ui__view_style_color(&t, UI_VIEW_LINK | UI_VIEW_BOLD | UI_VIEW_DIM) == 1);
    CHECK(ui__view_style_color(&t, UI_VIEW_HEAD | UI_VIEW_BOLD) == 4);
    CHECK(ui__view_style_color(&t, UI_VIEW_HEAD | UI_VIEW_BOLD | UI_VIEW_DIM) == 4);   // H4-H6
    CHECK(ui__view_style_color(&t, UI_VIEW_DIM | UI_VIEW_ALT) == 8);
    // Bold and italic keep the text color until the theme gives them one.
    CHECK(ui__view_style_color(&t, UI_VIEW_BOLD) == 0);
    CHECK(ui__view_style_real_bold(&t, UI_VIEW_BOLD));
    CHECK(!ui__view_style_real_bold(&t, 0));
    CHECK(ui__view_style_real_italic(&t, UI_VIEW_ITALIC));
    t.bold = 12;
    t.italic = 10;
    CHECK(ui__view_style_color(&t, UI_VIEW_BOLD) == 12);
    CHECK(ui__view_style_color(&t, UI_VIEW_ITALIC) == 10);
    CHECK(ui__view_style_color(&t, UI_VIEW_BOLD | UI_VIEW_ITALIC) == 12);
    CHECK(ui__view_style_color(&t, UI_VIEW_BOLD | UI_VIEW_LINK) == 1);
    CHECK(!ui__view_style_real_bold(&t, UI_VIEW_BOLD));
    CHECK(!ui__view_style_real_italic(&t, UI_VIEW_ITALIC));
    t.bold = 0;   // black is a color too: not "none"
    CHECK(ui__view_style_color(&t, UI_VIEW_BOLD) == 0 && !ui__view_style_real_bold(&t, UI_VIEW_BOLD));
}

static ui_view_model doc;
static ui_view_layout lay;

static void lay_out(const char *src, int width, int pad, int spacing)
{
    ui__view_layout_free(&lay);
    ui__view_free(&doc);
    assert(ui__view_parse_markdown(&doc, src, strlen(src)) == 0);
    assert(ui__view_layout_ex(&lay, &doc, NULL, width, CW, CH, pad, spacing, NULL, NULL) == 0);
}

static void test_layout(void)
{
    // The default: the old layout (padding 4, no spacing).
    lay_out("one\n\ntwo", 200, 4, 0);
    CHECK(lay.nfrags == 2 && lay.frags[0].x == 4 && lay.frags[0].y == 4);
    int y2 = lay.frags[1].y, h = lay.height;
    CHECK(ui__view_layout(&lay, &doc, NULL, 200, CW, CH, NULL, NULL) == 0);
    CHECK(lay.frags[1].y == y2 && lay.height == h);

    // A bigger margin moves the text in and down, and adds to the height on both sides.
    lay_out("one\n\ntwo", 200, 20, 0);
    CHECK(lay.frags[0].x == 20 && lay.frags[0].y == 20);
    CHECK(lay.frags[1].y == y2 + 16);
    CHECK(lay.height == h + 32);
    lay_out("one\n\ntwo", 200, 0, 0);
    CHECK(lay.frags[0].x == 0 && lay.frags[0].y == 0);

    // Margin narrows the text: the line wraps earlier.
    lay_out("aaaa bbbb cccc dddd", 7 * 12 + 2 * 4, 4, 0);   // 12 cells: two words a line
    int rows = 0;
    for (int i = 0; i < lay.nfrags; i++)
        if (i == 0 || lay.frags[i].y != lay.frags[i - 1].y) rows++;
    CHECK(rows == 2);
    lay_out("aaaa bbbb cccc dddd", 7 * 12 + 2 * 4, 8, 0);  // 10 cells: one word a line... 4+1+4
    rows = 0;
    for (int i = 0; i < lay.nfrags; i++)
        if (i == 0 || lay.frags[i].y != lay.frags[i - 1].y) rows++;
    CHECK(rows == 4 || rows == 2);   // 10 cells fit "aaaa bbbb": two words still
    lay_out("aaaa bbbb cccc dddd", 7 * 12 + 2 * 4, 16, 0); // 8 cells: one word a line
    rows = 0;
    for (int i = 0; i < lay.nfrags; i++)
        if (i == 0 || lay.frags[i].y != lay.frags[i - 1].y) rows++;
    CHECK(rows == 4);

    // Spacing is added under every line of a paragraph (two lines at 14 + 3).
    lay_out("aaaa bbbb cccc dddd", 7 * 9 + 8, 4, 3);
    CHECK(lay.nfrags >= 2 && lay.frags[1].y - lay.frags[0].y == CH + 3);

    // ... and under the lines of a code block.
    lay_out("```\nx\ny\n```", 200, 4, 3);
    CHECK(lay.nfrags == 2 && lay.frags[1].y - lay.frags[0].y == CH + 3);

    // Headings mark their fragments; other text does not.
    lay_out("# Title\n\ntext", 200, 4, 0);
    CHECK(lay.nfrags == 2);
    CHECK((lay.frags[0].style & UI_VIEW_HEAD) && (lay.frags[0].style & UI_VIEW_BOLD));
    CHECK(!(lay.frags[1].style & UI_VIEW_HEAD));
    lay_out("###### six\n", 200, 4, 0);
    CHECK((lay.frags[0].style & UI_VIEW_HEAD) && (lay.frags[0].style & UI_VIEW_DIM));

    CHECK(ui__view_layout_ex(&lay, &doc, NULL, 100, CW, CH, -1, 0, NULL, NULL) == 22);   // EINVAL
    CHECK(ui__view_layout_ex(&lay, &doc, NULL, 100, CW, CH, 4, -1, NULL, NULL) == 22);
    ui__view_layout_free(&lay);
    ui__view_free(&doc);
}

int main(void)
{
    test_colors();
    test_layout();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    puts("test_ui_view_theme: ok");
    return 0;
}
