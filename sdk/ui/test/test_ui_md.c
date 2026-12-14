// Host tests for the Markdown view widget (sdk/ui/md/ui_md.c, task 9.2.18c)
// against the fake window manager. The model and the layout have their own
// tests (test_ui_md_doc.c, test_ui_md_layout.c). Run with `make test` in kernel/.
//
// Geometry: font 0 is 7x14 px. The widget sits at (0, 0) of its window, so
// widget and window coordinates agree; the page starts at (6, 6) (bevel 2 +
// the layout's margin 4), and a short paragraph is 14 px high with 7 px between
// blocks.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "md_internal.h"
#include "ui.h"
#include "ui_internal.h"
#include "ui_md.h"

#define HID_ENTER 0x28
#define HID_TAB 0x2B
#define HID_SPACE 0x2C
#define HID_HOME 0x4A
#define HID_PAGEUP 0x4B
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_DOWN 0x51
#define HID_UP 0x52

static void quiet(bool on)
{
    static int saved = -1;
    fflush(stderr);
    if (on) {
        saved = dup(2);
        int null = open("/dev/null", O_WRONLY);
        assert(saved >= 0 && null >= 0);
        dup2(null, 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

static int links;
static char last_link[128];

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    assert(event == UI_LINK);
    links++;
    snprintf(last_link, sizeof last_link, "%s", (const char *)arg);
}

static void key(int hid, unsigned mods)
{
    fake_key(1, hid, 0, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, 0, mods, false);
    assert(ui_dispatch() == 0);
}

static void click(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void wheel(int dir)
{
    fake_press(1, dir > 0 ? FC_BUTTON_WHEEL_UP : FC_BUTTON_WHEEL_DOWN, 50, 50, true);
    assert(ui_dispatch() == 0);
}

static void repaint(ui_widget *w)
{
    fake_clear();
    ui_widget_invalidate(w);
    assert(ui_dispatch() == 0);
}

static void set(ui_widget *w, const char *md)
{
    assert(ui_md_set_text(w, md, strlen(md)) == 0);
}

// A window with the keyboard and a view of w x h at (0, 0), focused.
static ui_widget *setup(ui_window **win, int w, int h)
{
    fake_reset();
    assert(ui_init() == 0);
    *win = ui_window_new("M", 400, 300, 0);
    ui_widget *m = ui_md_new(*win, 0, 0, w, h, 0);
    assert(m != NULL);
    ui_on(m, UI_LINK, on_link, NULL);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(m) == 0);
    links = 0;
    last_link[0] = '\0';
    return m;
}

// "p\n\n" repeated: n paragraphs, 14 px each and 7 between: 21n - 7 high.
static char *paragraphs(int n, const char *word)
{
    char *s = malloc((size_t)n * (strlen(word) + 4) + 1);
    s[0] = '\0';
    for (int i = 0; i < n; i++) {
        strcat(s, word);
        strcat(s, "\n\n");
    }
    return s;
}

static void test_creation_and_misuse(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    quiet(true);
    assert(ui_md_new(win, 0, 0, 10, 10, 1) == NULL && errno == EINVAL);
    ui_widget *b = ui_button_new(win, 0, 0, 40, 20, "x");
    assert(ui_md_set_text(b, "a", 1) == -1 && errno == EINVAL);
    assert(ui_md_heading_count(b) == -1 && errno == EINVAL);
    assert(ui_md_heading(b, 0, NULL, NULL, NULL) == -1 && errno == EINVAL);
    assert(ui_md_scroll_to_anchor(b, "a") == -1 && errno == EINVAL);
    assert(ui_md_scroll(b) == -1 && errno == EINVAL);
    assert(ui_md_set_scroll(b, 0) == -1 && errno == EINVAL);
    assert(ui_md_set_text(m, NULL, 3) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_md_set_text(m, NULL, 0) == 0);
    assert(ui_md_heading_count(m) == 0);
    ui_exit();
}

static void test_fit(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("M", 600, 400, 0);
    ui_widget *m = ui_md_new(win, 0, 0, 0, 0, 0);
    int w, h;
    ui_widget_rect(m, NULL, NULL, &w, &h);
    assert(w == 60 * 7 + 12 + 16 && h == 20 * 14 + 12);
    ui_exit();
}

static void test_headings(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "# Hello World\n\ntext\n\n## Intro\n\n### Intro\n");
    assert(ui_md_heading_count(m) == 3);
    int level;
    const char *text, *anchor;
    assert(ui_md_heading(m, 0, &level, &text, &anchor) == 0);
    assert(level == 1 && strcmp(text, "Hello World") == 0 && strcmp(anchor, "hello-world") == 0);
    assert(ui_md_heading(m, 2, &level, NULL, &anchor) == 0);
    assert(level == 3 && strcmp(anchor, "intro-1") == 0);
    quiet(true);
    assert(ui_md_heading(m, 3, NULL, NULL, NULL) == -1 && errno == EINVAL);
    assert(ui_md_heading(m, -1, NULL, NULL, NULL) == -1 && errno == EINVAL);
    quiet(false);
    set(m, "# Other\n");
    assert(ui_md_heading_count(m) == 1);
    ui_md_heading(m, 0, NULL, &text, NULL);
    assert(strcmp(text, "Other") == 0);
    ui_exit();
}

static void *failing_realloc(void *p, size_t n)
{
    (void)p;
    (void)n;
    return NULL;
}

static void test_failure_keeps_page(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "# Keep\n");
    void *(*saved)(void *, size_t) = ui__md_realloc;
    ui__md_realloc = failing_realloc;
    quiet(true);
    assert(ui_md_set_text(m, "# New\n", 6) == -1 && errno == ENOMEM);
    quiet(false);
    ui__md_realloc = saved;
    assert(ui_md_heading_count(m) == 1);
    const char *text;
    ui_md_heading(m, 0, NULL, &text, NULL);
    assert(strcmp(text, "Keep") == 0);
    ui_exit();
}

static void test_styles(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 250, 250);
    set(m, "**b**\n\n*i*\n\n***bi***\n\n~~s~~\n\n[l](u)\n");
    repaint(m);
    // Bold: twice, one pixel apart.
    assert(fake_count("text 6,6 f0") == 1 && fake_count("text 7,6 f0") == 1);
    // Italic at y = 27: the top half (7 rows) one pixel right, the bottom half in place.
    assert(fake_count("clip 6,27 9x7") == 1 && fake_count("clip 6,34 9x7") == 1);
    assert(fake_count("text 7,27 f0") == 1 && fake_count("text 6,27 f0") == 1);
    // Bold italic at y = 48: four draws.
    assert(fake_count("text 7,48 f0") == 2 && fake_count("text 8,48 f0") == 1
           && fake_count("text 6,48 f0") == 1);
    // Strikethrough at y = 69 + 7.
    assert(fake_count("line 6,76 12,76") == 1);
    // A link: underline on its last pixel row (y = 90 + 13).
    assert(fake_count("line 6,103 12,103") == 1);
    ui_exit();
}

static void test_paint_skips_far_fragments(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    char *s = paragraphs(30, "line");
    set(m, s);
    free(s);
    repaint(m);
    // 96 px of view show paragraphs 0-4 (y 0, 21, ..., 84 + 14 > 96 is cut), never the far ones.
    assert(fake_count("\"line\"") >= 5 && fake_count("\"line\"") <= 6);
    ui_md_set_scroll(m, 300);
    repaint(m);
    assert(fake_count("\"line\"") >= 4 && fake_count("\"line\"") <= 6);
    ui_exit();
}

static void test_scroll(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    // Short: no bar, set_scroll clamps to 0.
    set(m, "x\n");
    assert(!ui_widget_visible(m->first));
    assert(ui_md_set_scroll(m, 100) == 0 && ui_md_scroll(m) == 0);
    // Tall: 30 paragraphs are 631 px with the margins; the view is 96, so the top reaches 535.
    char *s = paragraphs(30, "p");
    set(m, s);
    free(s);
    assert(ui_widget_visible(m->first));
    assert(ui_md_set_scroll(m, 100) == 0 && ui_md_scroll(m) == 100);
    assert(ui_md_set_scroll(m, 10000) == 0 && ui_md_scroll(m) == 535);
    assert(ui_md_set_scroll(m, -5) == 0 && ui_md_scroll(m) == 0);
    wheel(-1);
    assert(ui_md_scroll(m) == 42);
    wheel(1);
    assert(ui_md_scroll(m) == 0);
    wheel(1);
    assert(ui_md_scroll(m) == 0);
    key(HID_DOWN, 0);
    assert(ui_md_scroll(m) == 14);
    key(HID_UP, 0);
    assert(ui_md_scroll(m) == 0);
    key(HID_PAGEDOWN, 0);
    assert(ui_md_scroll(m) == 82);
    key(HID_SPACE, 0);
    assert(ui_md_scroll(m) == 164);
    key(HID_PAGEUP, 0);
    assert(ui_md_scroll(m) == 82);
    key(HID_END, 0);
    assert(ui_md_scroll(m) == 535);
    key(HID_DOWN, 0);
    assert(ui_md_scroll(m) == 535);
    key(HID_HOME, 0);
    assert(ui_md_scroll(m) == 0);
    // The scrollbar's down arrow scrolls one line.
    click(190, 92);
    assert(ui_md_scroll(m) == 14);
    // A new text goes back to the top.
    set(m, "# x\n");
    assert(ui_md_scroll(m) == 0);
    ui_exit();
}

static void test_anchor(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    char *p = paragraphs(20, "filler");
    char *s = malloc(strlen(p) * 2 + 100);
    sprintf(s, "# First\n\n%s# Second\n\n%s# Last\n\nend\n", p, p);
    free(p);
    set(m, s);
    free(s);
    key(HID_END, 0);
    int end = ui_md_scroll(m);
    key(HID_HOME, 0);
    assert(ui_md_scroll_to_anchor(m, "second") == 0);
    int second = ui_md_scroll(m);
    assert(second > 400 && second < end);
    assert(ui_md_scroll_to_anchor(m, "first") == 0 && ui_md_scroll(m) == 4);   // the layout margin
    assert(ui_md_scroll_to_anchor(m, "last") == 0 && ui_md_scroll(m) == end);   // clamped
    ui_md_set_scroll(m, 50);
    assert(ui_md_scroll_to_anchor(m, "nothing") == -1 && errno == ENOENT);
    assert(ui_md_scroll(m) == 50);
    ui_exit();
}

static void test_mouse_links(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "[a](#x) b\n\n[c](http://c)\n");
    click(8, 10);
    assert(links == 1 && strcmp(last_link, "#x") == 0);   // emitted, not followed
    click(60, 10);                                          // "b" is not a link
    assert(links == 1);
    click(8, 32);                                          // second paragraph at y = 27
    assert(links == 2 && strcmp(last_link, "http://c") == 0);
    // Press on a link, release elsewhere: nothing; press off, release on: nothing.
    fake_press(1, UI_BUTTON_LEFT, 8, 10, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, 100, 80, false);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, 100, 80, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, 8, 10, false);
    assert(ui_dispatch() == 0);
    assert(links == 2);
    // Clicking after scrolling uses the page's coordinates.
    char *p = paragraphs(10, "p");
    char *s = malloc(strlen(p) + 40);
    sprintf(s, "%s[far](#far)\n", p);
    set(m, s);
    free(p);
    free(s);
    ui_md_set_scroll(m, 10000);
    click(8, 86);
    assert(links == 3 && strcmp(last_link, "#far") == 0);
    ui_exit();
}

static void test_keyboard_links(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    ui_widget *other = ui_button_new(win, 0, 150, 60, 20, "ok");
    set(m, "[a](#x)\n\n[b](#y)\n");
    key(HID_ENTER, 0);                       // no focused link: not handled
    assert(links == 0);
    repaint(m);
    assert(fake_count("pixels") == 0);       // no focus box yet
    key(HID_TAB, 0);
    repaint(m);
    assert(fake_count("pixels") == 1);       // the focus box: dotted pixels
    key(HID_ENTER, 0);
    assert(links == 1 && strcmp(last_link, "#x") == 0);
    key(HID_TAB, 0);
    key(HID_ENTER, 0);
    assert(links == 2 && strcmp(last_link, "#y") == 0);
    key(HID_TAB, UI_MOD_SHIFT);
    key(HID_ENTER, 0);
    assert(links == 3 && strcmp(last_link, "#x") == 0);
    key(HID_TAB, UI_MOD_SHIFT);              // before the first link: focus leaves
    assert(!ui_widget_has_focus(m));
    ui_widget_focus(m);
    key(HID_TAB, 0);
    key(HID_TAB, 0);
    key(HID_TAB, 0);                         // after the last: to the next widget
    assert(!ui_widget_has_focus(m) && ui_widget_has_focus(other));
    // Tab scrolls the link into view.
    ui_widget_focus(m);
    char *p = paragraphs(20, "p");
    char *s = malloc(strlen(p) + 40);
    sprintf(s, "%s[far](#far)\n", p);
    set(m, s);
    free(p);
    free(s);
    key(HID_TAB, 0);
    assert(ui_md_scroll(m) > 300);
    key(HID_ENTER, 0);
    assert(strcmp(last_link, "#far") == 0);
    ui_exit();
}

static void test_wrapped_link_focus_boxes(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 100, 100);
    set(m, "[aaaa bbbb cccc dddd eeee](#w)\n");   // 24 cells: wraps over several lines
    key(HID_TAB, 0);
    repaint(m);
    assert(fake_count("line ") >= 2);     // an underline per piece
    assert(fake_count("pixels") >= 2);    // and a focus box
    key(HID_ENTER, 0);
    assert(links == 1 && strcmp(last_link, "#w") == 0);
    ui_exit();
}

static void test_resize(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    char *s = paragraphs(30, "aaaa bbbb cccc dddd");   // one line at 200 wide (with the bar)
    set(m, s);
    ui_md_set_scroll(m, 214);                          // block 10 at the top (4 + 10 * 21)
    assert(ui_md_scroll(m) == 214);
    ui_widget_move(m, 0, 0, 100, 100);                 // two lines per paragraph: 35 px a block
    assert(ui_md_scroll(m) == 354);
    ui_widget_move(m, 0, 0, 200, 100);
    assert(ui_md_scroll(m) == 214);
    // The bar appears when the page no longer fits.
    set(m, "a\n\nb\n\nc\n\nd\n");
    assert(!ui_widget_visible(m->first));
    ui_widget_move(m, 0, 0, 200, 50);
    assert(ui_widget_visible(m->first));
    free(s);
    ui_exit();
}

static void test_font_change(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "hello\n");
    assert(ui_widget_set_font(m, 4) == 0);
    repaint(m);
    assert(fake_count("text 6,6 f4 c") == 1);
    ui_exit();
}

int main(void)
{
    test_creation_and_misuse();
    test_fit();
    test_headings();
    test_failure_keeps_page();
    test_styles();
    test_paint_skips_far_fragments();
    test_scroll();
    test_anchor();
    test_mouse_links();
    test_keyboard_links();
    test_wrapped_link_focus_boxes();
    test_resize();
    test_font_change();
    printf("test_ui_md: all passed\n");
    return 0;
}
