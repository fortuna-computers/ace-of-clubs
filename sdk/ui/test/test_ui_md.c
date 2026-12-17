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
    // 16.28d: a wheel step moves the pixels on the card and paints the strip scrolled in.
    assert(ui_dispatch() == 0);
    fake_clear();
    wheel(-1);
    assert(ui_md_scroll(m) == 42);
    assert(fake_count("scroll 0,42 c15") == 1);
    assert(fake_count("clip 2,56 180x42") >= 1);   // the strip: the last 42 rows of the view
    assert(fake_count("clip 2,2 180x96") == 1);    // only the scroll's own clip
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

// ---- Selection and copy (9.2.18d2) ----

#define HID_A 0x04
#define HID_C 0x06
#define HID_INSERT 0x49

static void clip_is(const char *want)
{
    if (strcmp(fake_clip(), want) != 0)
        fprintf(stderr, "clipboard \"%s\", want \"%s\"\n", fake_clip(), want);
    assert(strcmp(fake_clip(), want) == 0);
}

static void press_at(int x, int y, unsigned mods)
{
    fake_press_mods(1, UI_BUTTON_LEFT, x, y, true, mods);
    assert(ui_dispatch() == 0);
}

static void move_to(int x, int y)
{
    fake_move(1, x, y, 1);
    assert(ui_dispatch() == 0);
}

static void release_at(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void drag(int x0, int y0, int x1, int y1)
{
    press_at(x0, y0, 0);
    move_to(x1, y1);
    release_at(x1, y1);
}

// "alpha beta" at y 6..20 (cell n spans x 6+7n..), "gamma delta" at y 27..41.
#define TWO "alpha beta\n\ngamma delta\n"

static void test_select_drag_and_copy(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, TWO);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);          // nothing selected
    fake_clip_put(0, "keep");
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);
    clip_is("keep");
    drag(49, 10, 28, 31);                                  // "beta" .. "gam"
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("beta\n\ngam");
    // A still click clears it.
    click(10, 10);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);
    // Backwards.
    drag(28, 31, 49, 10);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("beta\n\ngam");
    // Cut and Paste are refused.
    assert(ui_widget_edit(m, UI_EDIT_CUT) == 0 && ui_widget_edit(m, UI_EDIT_PASTE) == 0);
    // Select All, then Ctrl+C and Ctrl+Ins.
    fake_clip_put(0, "");
    key(HID_A, UI_MOD_CTRL);
    key(HID_C, UI_MOD_CTRL);
    clip_is("alpha beta\n\ngamma delta");
    fake_clip_put(0, "");
    key(HID_INSERT, UI_MOD_CTRL);
    clip_is("alpha beta\n\ngamma delta");
    // A new text clears the selection; a resize keeps it.
    fake_clip_put(0, "");
    ui_widget_move(m, 0, 0, 150, 100);
    assert(ui_dispatch() == 0);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("alpha beta\n\ngamma delta");
    set(m, TWO);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);
    ui_exit();
}

static void test_select_links(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "[ab](#x) c\n");
    drag(8, 10, 10, 10);                                   // 2 px: still a click
    assert(links == 1 && strcmp(last_link, "#x") == 0);
    drag(8, 10, 18, 10);                                   // 10 px: a selection
    assert(links == 1);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("ab");
    ui_exit();
}

static void test_select_words(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, TWO);
    fake_press_double(1, UI_BUTTON_LEFT, 49, 10);
    assert(ui_dispatch() == 0);
    release_at(49, 10);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("beta");
    // A drag after the double click extends by whole words.
    fake_press_double(1, UI_BUTTON_LEFT, 49, 10);
    assert(ui_dispatch() == 0);
    move_to(28, 31);
    release_at(28, 31);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("beta\n\ngamma");
    // Shift+click extends from the anchor.
    click(49, 10);
    press_at(28, 31, UI_MOD_SHIFT);
    release_at(28, 31);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("beta\n\ngam");
    assert(links == 0);
    ui_exit();
}

static void test_select_paint(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "alpha\n");
    assert(ui_widget_edit(m, UI_EDIT_SELECT_ALL) == 1);
    repaint(m);
    char want[80];
    snprintf(want, sizeof want, "rect 6,6 35x14 c%d fill", ui_color(UI_COLOR_HIGHLIGHT));
    assert(fake_count(want) == 1);
    snprintf(want, sizeof want, "text 6,6 f0 c%d", ui_color(UI_COLOR_HIGHLIGHT_TEXT));
    assert(fake_count(want) == 1);
    // A part of it only.
    drag(13, 10, 27, 10);                                  // "lp"
    repaint(m);
    snprintf(want, sizeof want, "rect 13,6 14x14 c%d fill", ui_color(UI_COLOR_HIGHLIGHT));
    assert(fake_count(want) == 1);
    ui_exit();
}

// 16.41: changing the selection repaints only the lines that changed.
static void test_select_repaints_less(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "alpha beta\n\ngamma delta\n\nomega\n");   // lines at y 6, 27, 48 (14 px high)
    repaint(m);
    // A drag inside the first line: only that line's rectangle is painted.
    fake_clear();
    press_at(13, 10, 0);
    move_to(41, 10);
    assert(fake_count("clip 2,6 196x14") > 0 && fake_count("clip 2,27 ") == 0 && fake_count("clip 2,2 ") == 0);
    // Extending it into the second line adds that line, never the third.
    fake_clear();
    move_to(41, 31);
    assert(fake_count("clip 2,48 ") == 0 && fake_count("clip 2,2 ") == 0);
    release_at(41, 31);
    // Clearing it (a plain click) repaints the lines it covered, not the third.
    fake_clear();
    press_at(100, 52, 0);
    assert(fake_count("clip 2,6 196x35") > 0 && fake_count("clip 2,2 ") == 0);
    release_at(100, 52);
    ui_exit();
}

static void test_select_menu(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, TWO);
    fake_clear();
    fake_press(1, UI_BUTTON_RIGHT, 20, 10, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_RIGHT, 20, 10, false);
    assert(ui_dispatch() == 0);
    assert(fake_count("menu popup 1 20,10 5") == 1);
    assert(fake_count("menu item 1 f0x2 \"Cut\"") == 1);
    assert(fake_count("menu item 2 f0x2 \"Copy\"") == 1);       // nothing selected
    assert(fake_count("menu item 3 f0x2 \"Paste\"") == 1);
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE, .popup_done = { .window = 1, .picked = false } });
    assert(ui_dispatch() == 0);
    drag(49, 10, 28, 31);
    fake_clear();
    fake_press(1, UI_BUTTON_RIGHT, 20, 10, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_RIGHT, 20, 10, false);
    assert(ui_dispatch() == 0);
    assert(fake_count("menu item 2 f0x0 \"Copy\"") == 1);
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE, .popup_done = { .window = 1, .picked = true, .id = 2 } });
    assert(ui_dispatch() == 0);
    clip_is("beta\n\ngam");
    ui_exit();
}

static void test_select_autoscroll(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    char *p = paragraphs(20, "line");
    set(m, p);
    free(p);
    press_at(10, 10, 0);
    move_to(10, 130);                                      // below the view
    assert(ui_md_scroll(m) == 0);
    fake_advance(50);
    assert(ui_dispatch() == 0);
    int s1 = ui_md_scroll(m);
    assert(s1 > 0);
    fake_advance(50);
    assert(ui_dispatch() == 0);
    assert(ui_md_scroll(m) > s1);
    release_at(10, 130);
    int s2 = ui_md_scroll(m);
    fake_advance(100);
    assert(ui_dispatch() == 0);
    assert(ui_md_scroll(m) == s2);                         // the timer is gone
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    assert(strlen(fake_clip()) > 20);
    ui_exit();
}

static void test_select_too_big(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    size_t n = 70000;
    char *big = malloc(n + 2);
    memset(big, 'a', n);
    big[n] = '\n';
    big[n + 1] = '\0';
    assert(ui_md_set_text(m, big, n + 1) == 0);
    free(big);
    assert(ui_widget_edit(m, UI_EDIT_SELECT_ALL) == 1);
    fake_clip_put(0, "keep");
    quiet(true);
    errno = 0;
    int r = ui_widget_edit(m, UI_EDIT_COPY);
    quiet(false);
    assert(r == -1 && errno == EFBIG);
    clip_is("keep");
    ui_exit();
}

// HTML pages (14.3e): same widget, title and charset, links, a failed set keeps the page.
static void test_html(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 300, 200);
    const char *page = "<title>Doc</title><h1>Head</h1><p>See <a href=\"/x\">x</a> and \xE9.</p>"
                       "<table><tr><td>a</td><td>b</td></tr></table><ul><li>one<li>two</ul>"
                       "<pre>code</pre><img src=\"i.png\" alt=\"pic\">";
    assert(ui_md_set_html(m, page, strlen(page), "iso-8859-1") == 0);
    assert(strcmp(ui_md_title(m), "Doc") == 0 && ui_md_charset_known(m));
    assert(ui_md_heading_count(m) == 1);
    repaint(m);
    set(m, "# md\n");
    assert(strcmp(ui_md_title(m), "") == 0 && ui_md_charset_known(m));
    assert(ui_md_set_html(m, "x", 1, "shift_jis") == 0 && !ui_md_charset_known(m));
    assert(ui_md_heading_count(m) == 0);
    assert(ui_md_set_html(m, NULL, 3, NULL) == -1 && errno == EINVAL);
    assert(ui_md_set_html(m, NULL, 0, NULL) == 0);
    assert(ui_md_set_html(m, "<h1>Keep</h1>", 13, NULL) == 0);
    void *(*saved)(void *, size_t) = ui__md_realloc;
    ui__md_realloc = failing_realloc;
    quiet(true);
    assert(ui_md_set_html(m, "<h1>New</h1>", 12, NULL) == -1 && errno == ENOMEM);
    quiet(false);
    ui__md_realloc = saved;
    const char *text;
    assert(ui_md_heading(m, 0, NULL, &text, NULL) == 0 && strcmp(text, "Keep") == 0);
    ui_exit();
}


// ---- Form fields (14.3g) ----

static int forms;
static char form_action[64], form_method[8], form_data[512];

static void on_form(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    assert(event == UI_FORM);
    const ui_md_submit *s = arg;
    forms++;
    snprintf(form_action, sizeof form_action, "%s", s->action);
    snprintf(form_method, sizeof form_method, "%s", s->method);
    assert(s->data_len == strlen(s->data));
    snprintf(form_data, sizeof form_data, "%s", s->data);
}

// The widget of doc field i (the form code marks them with user i + 1), or NULL.
static ui_widget *field_of(ui_widget *w, int i)
{
    for (ui_widget *c = w->first; c != NULL; c = c->next) {
        if ((c->flags & UI_FOCUSABLE) && ui_widget_user(c) == (void *)(intptr_t)(i + 1))
            return c;
        ui_widget *r = field_of(c, i);
        if (r != NULL)
            return r;
    }
    return NULL;
}

static int count_fields(ui_widget *w)
{
    int n = 0;
    for (ui_widget *c = w->first; c != NULL; c = c->next)
        n += (ui_widget_user(c) != NULL && (c->flags & UI_FOCUSABLE) ? 1 : 0) + count_fields(c);
    return n;
}

static ui_widget *html_form(ui_window **win, const char *page)
{
    ui_widget *m = setup(win, 380, 250);
    ui_on(m, UI_FORM, on_form, NULL);
    assert(ui_md_set_html(m, page, strlen(page), NULL) == 0);
    forms = 0;
    form_data[0] = '\0';
    return m;
}

static void click_widget(ui_widget *c)
{
    ui_rect r = ui__abs_rect(c);
    click(r.x + r.w / 2, r.y + r.h / 2);
}

static const char *FORM_PAGE =
    "<form action=\"/post\" method=\"post\">"
    "<input name=a value=1> <input name=b size=5 value=\"x y\"> <input type=hidden name=h value=\"1&amp;2\">"
    "<input type=checkbox name=c checked> <input type=checkbox name=off>"
    "<input type=radio name=r value=1> <input type=radio name=r value=2 checked>"
    "<select name=s><option value=a>A<option value=b selected>B</select>"
    "<textarea name=t rows=2>l1\nl2</textarea>"
    "<input type=reset> <input type=submit name=go value=Go></form>";
enum { F_A, F_B, F_H, F_C, F_OFF, F_R1, F_R2, F_S, F_T, F_RESET, F_GO };

static void test_form_widgets_and_submit(void)
{
    ui_window *win;
    ui_widget *m = html_form(&win, FORM_PAGE);
    // Every field with a box has a widget (the hidden one has none); the boxes are in the view.
    assert(count_fields(m) == 10 && field_of(m, F_H) == NULL);
    for (int i = 0; i <= F_GO; i++) {
        ui_widget *c = field_of(m, i);
        if (i == F_H)
            continue;
        assert(c != NULL);
        if (!c->hidden)
            assert(ui__abs_rect(c).x >= 0 && ui__abs_rect(c).w > 0);
    }
    assert(strcmp(ui_widget_text(field_of(m, F_B)), "x y") == 0);
    assert(ui_check_get(field_of(m, F_C)) && !ui_check_get(field_of(m, F_OFF)));
    assert(!ui_radio_get(field_of(m, F_R1)) && ui_radio_get(field_of(m, F_R2)));
    assert(ui_list_selected(field_of(m, F_S)) == 1);
    repaint(m);
    click_widget(field_of(m, F_GO));
    assert(forms == 1 && strcmp(form_action, "/post") == 0 && strcmp(form_method, "POST") == 0);
    assert(strcmp(form_data, "a=1&b=x+y&h=1%262&c=on&r=2&s=b&t=l1%0D%0Al2&go=Go") == 0);
    // Edits show in the data: text, a toggled box, another radio, another option.
    ui_widget_set_text(field_of(m, F_A), "\xC3\xA9&=");
    ui_check_set(field_of(m, F_OFF), true);
    ui_check_set(field_of(m, F_C), false);
    ui_radio_set(field_of(m, F_R1));
    assert(!ui_radio_get(field_of(m, F_R2)));
    ui_list_select(field_of(m, F_S), 0, true);
    click_widget(field_of(m, F_GO));
    assert(forms == 2);
    assert(strcmp(form_data, "a=%C3%A9%26%3D&b=x+y&h=1%262&off=on&r=1&s=a&t=l1%0D%0Al2&go=Go") == 0);
    ui_exit();
}

static void test_form_enter_and_typing(void)
{
    ui_window *win;
    ui_widget *m = html_form(&win, FORM_PAGE);
    ui_widget *a = field_of(m, F_A);
    click_widget(a);
    assert(ui_widget_has_focus(a));
    fake_key(1, 0x14, 'q', 0, true);        // HID_Q
    assert(ui_dispatch() == 0);
    assert(strcmp(ui_widget_text(a), "1q") == 0);
    key(HID_ENTER, 0);                      // Enter in a text field: the first submit button counts
    assert(forms == 1 && strcmp(form_data, "a=1q&b=x+y&h=1%262&c=on&r=2&s=b&t=l1%0D%0Al2&go=Go") == 0);
    ui_exit();

    // No submit button: Enter submits anyway; a field outside any form does nothing.
    m = html_form(&win, "<form action=\"/g\"><input name=q value=z></form><input name=out>");
    click_widget(field_of(m, 0));
    key(HID_ENTER, 0);
    assert(forms == 1 && strcmp(form_data, "q=z") == 0 && strcmp(form_method, "GET") == 0);
    click_widget(field_of(m, 1));
    key(HID_ENTER, 0);
    assert(forms == 1);
    ui_exit();

    // A form with no action: empty, the program knows the page's URL.
    m = html_form(&win, "<form><input name=q value=z><input type=submit></form>");
    click_widget(field_of(m, 1));
    assert(forms == 1 && strcmp(form_action, "") == 0 && strcmp(form_data, "q=z") == 0);
    ui_exit();
}

static void test_form_multipart_and_disabled(void)
{
    ui_window *win;
    ui_widget *m = html_form(&win,
        "<form action=\"/up\" method=post enctype=\"multipart/form-data\"><input name=q value=z>"
        "<input type=file name=f><input type=submit></form>");
    ui_widget *go = field_of(m, 2);
    assert(strcmp(ui_widget_text(go), "(not supported)") == 0 && !ui_widget_enabled(go));
    assert(strcmp(ui_widget_text(field_of(m, 1)), "(not supported)") == 0 && !ui_widget_enabled(field_of(m, 1)));
    click_widget(field_of(m, 0));
    quiet(true);
    key(HID_ENTER, 0);
    quiet(false);
    assert(forms == 0);
    ui_exit();

    m = html_form(&win, "<form><input name=a value=1 disabled><input name=b value=2><input type=submit></form>");
    assert(!ui_widget_enabled(field_of(m, 0)));
    click_widget(field_of(m, 2));
    assert(forms == 1 && strcmp(form_data, "b=2") == 0);
    ui_exit();
}

static void test_form_radio_groups_and_reset(void)
{
    ui_window *win;
    ui_widget *m = html_form(&win,
        "<form action=\"/x\"><input type=radio name=r value=1 checked><input type=radio name=r value=2>"
        "<input type=radio name=q value=1><input type=radio name=q value=2 checked>"
        "<input name=t value=start><input type=checkbox name=c><input type=reset value=Clear>"
        "<input type=submit name=go></form><form><input type=radio name=r value=9 checked></form>");
    enum { R1, R2, Q1, Q2, T, C, CLEAR, GO, OTHER };
    // One group per name and form: the other group and the other form don't notice.
    ui_radio_set(field_of(m, R2));
    assert(ui_radio_get(field_of(m, R2)) && !ui_radio_get(field_of(m, R1)));
    assert(ui_radio_get(field_of(m, Q2)) && !ui_radio_get(field_of(m, Q1)));
    assert(ui_radio_get(field_of(m, OTHER)));
    ui_radio_set(field_of(m, Q1));
    assert(ui_radio_get(field_of(m, R2)) && ui_radio_get(field_of(m, Q1)));
    ui_widget_set_text(field_of(m, T), "changed");
    ui_check_set(field_of(m, C), true);
    click_widget(field_of(m, GO));
    assert(strcmp(form_data, "r=2&q=1&t=changed&c=on&go=") == 0);
    // Reset: the first form goes back to the HTML, the second form keeps its state.
    ui_radio_set(field_of(m, OTHER));
    click_widget(field_of(m, CLEAR));
    assert(ui_radio_get(field_of(m, R1)) && !ui_radio_get(field_of(m, R2)));
    assert(ui_radio_get(field_of(m, Q2)) && !ui_radio_get(field_of(m, Q1)));
    assert(strcmp(ui_widget_text(field_of(m, T)), "start") == 0 && !ui_check_get(field_of(m, C)));
    assert(ui_radio_get(field_of(m, OTHER)));
    assert(count_fields(m) == 9);
    repaint(m);
    click_widget(field_of(m, GO));
    assert(strcmp(form_data, "r=1&q=2&t=start&go=") == 0);
    ui_exit();
}

static void test_form_tab_order(void)
{
    ui_window *win;
    fake_reset();
    assert(ui_init() == 0);
    win = ui_window_new("M", 400, 300, 0);
    ui_widget *before = ui_button_new(win, 0, 250, 60, 20, "Before");
    ui_widget *m = ui_md_new(win, 0, 0, 380, 200, 0);
    ui_widget *after = ui_button_new(win, 100, 250, 60, 20, "After");
    ui_on(m, UI_LINK, on_link, NULL);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    const char *page = "<p><a href=\"one\">l1</a> <input name=a> <input type=checkbox name=c>"
                       " <a href=\"two\">l2</a> <input name=d disabled> <input name=e></p>";
    assert(ui_md_set_html(m, page, strlen(page), NULL) == 0);
    links = 0;
    ui_widget_focus(before);
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(m));                              // the view itself
    key(HID_TAB, 0);                                             // link one
    key(HID_ENTER, 0);
    assert(links == 1 && strcmp(last_link, "one") == 0);
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(field_of(m, 0)));
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(field_of(m, 1)));
    key(HID_TAB, 0);                                             // link two
    assert(ui_widget_has_focus(m));
    key(HID_ENTER, 0);
    assert(links == 2 && strcmp(last_link, "two") == 0);
    key(HID_TAB, 0);                                             // the disabled field is skipped
    assert(ui_widget_has_focus(field_of(m, 3)));
    key(HID_TAB, 0);                                             // past the last stop: the next widget
    assert(ui_widget_has_focus(after));
    key(HID_TAB, 0);                                             // and round to the first
    assert(ui_widget_has_focus(before));
    ui_widget_focus(after);
    key(HID_TAB, UI_MOD_SHIFT);                                  // back into the view
    assert(ui_widget_has_focus(m));
    key(HID_TAB, UI_MOD_SHIFT);
    assert(ui_widget_has_focus(before));
    // Shift+Tab inside: from a field back to the link before it, then out.
    ui_widget_focus(field_of(m, 0));
    key(HID_TAB, UI_MOD_SHIFT);
    assert(ui_widget_has_focus(m));
    key(HID_TAB, UI_MOD_SHIFT);
    assert(ui_widget_has_focus(before));
    ui_exit();
}

// The browser's way: a submit loads the next page into the same view, from the callback.
static void replace_page(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    assert(ui_md_set_html(w, "<p>done</p>", 11, NULL) == 0);
}

static void test_form_scroll_and_replace(void)
{
    ui_window *win;
    char *tall = malloc(8192);
    strcpy(tall, "<form>");
    for (int i = 0; i < 40; i++)
        strcat(tall, "<p>line</p>");
    strcat(tall, "<p><input name=last value=end></p><input type=submit></form>");
    ui_widget *m = html_form(&win, tall);
    free(tall);
    ui_widget *last = field_of(m, 0);
    assert(last != NULL && last->hidden);                        // below the view
    ui_md_set_scroll(m, 100000);
    assert(!last->hidden);
    int sc = ui_md_scroll(m);
    ui_rect r = ui__abs_rect(last);
    assert(r.y >= 2 && r.y + r.h <= 2 + 246 && r.x == 2 + 4);   // inside the view, at the page's margin
    ui_md_set_scroll(m, sc - 7);
    assert(ui__abs_rect(last).y == r.y + 7);                     // moved with the page
    ui_md_set_scroll(m, 0);
    assert(last->hidden);
    // Tab shows a field that is out of view.
    ui_widget_focus(m);
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(last) && ui_md_scroll(m) > 0 && !last->hidden);
    // A new page destroys the widgets of the old one.
    assert(count_fields(m) == 2);
    assert(ui_md_set_html(m, "<input name=n>", 14, NULL) == 0);
    ui_dispatch();
    assert(count_fields(m) == 1 && ui_md_scroll(m) == 0);
    assert(ui_md_set_text(m, "plain", 5) == 0);
    ui_dispatch();
    assert(count_fields(m) == 0);
    // Submitting from the callback may replace the page (the browser does).
    const char *f = "<form><input name=a><input type=submit></form>";
    assert(ui_md_set_html(m, f, strlen(f), NULL) == 0);
    ui_on(m, UI_FORM, replace_page, NULL);
    click_widget(field_of(m, 1));
    ui_dispatch();
    assert(count_fields(m) == 0 && ui_md_set_text(m, "x", 1) == 0);
    ui_exit();
}

int main(void)
{
    test_form_widgets_and_submit();
    test_form_enter_and_typing();
    test_form_multipart_and_disabled();
    test_form_radio_groups_and_reset();
    test_form_tab_order();
    test_form_scroll_and_replace();
    test_html();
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
    test_select_drag_and_copy();
    test_select_links();
    test_select_words();
    test_select_paint();
    test_select_repaints_less();
    test_select_menu();
    test_select_autoscroll();
    test_select_too_big();
    printf("test_ui_md: all passed\n");
    return 0;
}
