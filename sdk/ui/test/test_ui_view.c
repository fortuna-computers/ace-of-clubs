// Host tests for the Markdown view widget (sdk/ui/view/ui_view.c, task 9.2.18c)
// against the fake window manager. The model and the layout have their own
// tests (test_ui_view_doc.c, test_ui_view_layout.c). Run with `make test` in kernel/.
//
// Geometry: font 0 is 7x14 px. The widget sits at (0, 0) of its window, so
// widget and window coordinates agree; the page starts at (6, 6) (bevel 2 +
// the layout's margin 4), and a short paragraph is 14 px high with 7 px between
// blocks.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "view_internal.h"
#include "ui.h"
#include "ui_internal.h"
#include "ui_view.h"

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
static unsigned last_mods;
static int last_button = -1;

static void on_link(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    assert(event == UI_LINK);
    links++;
    const ui_view_link *l = arg;
    snprintf(last_link, sizeof last_link, "%s", l->target);
    last_mods = l->mods;
    last_button = l->button;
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
    assert(ui_view_set_markdown(w, md, strlen(md)) == 0);
}

// A window with the keyboard and a view of w x h at (0, 0), focused.
static ui_widget *setup(ui_window **win, int w, int h)
{
    fake_reset();
    assert(ui_init() == 0);
    *win = ui_window_new("M", 400, 300, 0);
    ui_widget *m = ui_view_new(*win, 0, 0, w, h, 0);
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
    assert(ui_view_new(win, 0, 0, 10, 10, 1) == NULL && errno == EINVAL);
    ui_widget *b = ui_button_new(win, 0, 0, 40, 20, "x");
    assert(ui_view_set_markdown(b, "a", 1) == -1 && errno == EINVAL);
    assert(ui_view_heading_count(b) == -1 && errno == EINVAL);
    assert(ui_view_heading(b, 0, NULL, NULL, NULL) == -1 && errno == EINVAL);
    assert(ui_view_scroll_to_anchor(b, "a") == -1 && errno == EINVAL);
    assert(ui_view_scroll(b) == -1 && errno == EINVAL);
    assert(ui_view_set_scroll(b, 0) == -1 && errno == EINVAL);
    assert(ui_view_set_markdown(m, NULL, 3) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_view_set_markdown(m, NULL, 0) == 0);
    assert(ui_view_heading_count(m) == 0);
    ui_exit();
}

static void test_fit(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("M", 600, 400, 0);
    ui_widget *m = ui_view_new(win, 0, 0, 0, 0, 0);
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
    assert(ui_view_heading_count(m) == 3);
    int level;
    const char *text, *anchor;
    assert(ui_view_heading(m, 0, &level, &text, &anchor) == 0);
    assert(level == 1 && strcmp(text, "Hello World") == 0 && strcmp(anchor, "hello-world") == 0);
    assert(ui_view_heading(m, 2, &level, NULL, &anchor) == 0);
    assert(level == 3 && strcmp(anchor, "intro-1") == 0);
    quiet(true);
    assert(ui_view_heading(m, 3, NULL, NULL, NULL) == -1 && errno == EINVAL);
    assert(ui_view_heading(m, -1, NULL, NULL, NULL) == -1 && errno == EINVAL);
    quiet(false);
    set(m, "# Other\n");
    assert(ui_view_heading_count(m) == 1);
    ui_view_heading(m, 0, NULL, &text, NULL);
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
    void *(*saved)(void *, size_t) = ui__view_realloc;
    ui__view_realloc = failing_realloc;
    quiet(true);
    assert(ui_view_set_markdown(m, "# New\n", 6) == -1 && errno == ENOMEM);
    quiet(false);
    ui__view_realloc = saved;
    assert(ui_view_heading_count(m) == 1);
    const char *text;
    ui_view_heading(m, 0, NULL, &text, NULL);
    assert(strcmp(text, "Keep") == 0);
    ui_exit();
}

// ---- ui_view_load_* (18.16.5a): the page is made on the worker thread ----

static int loaded_n;
static int loaded_err = -1;

static void on_loaded(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    assert(event == UI_LOADED);
    loaded_n++;
    loaded_err = *(int *)arg;
}

// Runs the main loop until n more UI_LOADED arrived (at most 5 s); then a few more rounds, to
// see that no extra one comes.
static void wait_loaded(int n)
{
    int want = loaded_n + n;
    for (int i = 0; i < 5000 && loaded_n < want; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(loaded_n == want);
    for (int i = 0; i < 20; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(loaded_n == want);
}

static ui_widget *loading_setup(ui_window **win)
{
    ui_widget *m = setup(win, 200, 100);
    ui_on(m, UI_LOADED, on_loaded, NULL);
    loaded_n = 0;
    loaded_err = -1;
    return m;
}

static void test_load_shows_the_page(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    set(m, "# Old\n");
    const char *html = "<html><head><title>New</title></head><body><h1>One</h1><h2>Two</h2></body></html>";
    assert(ui_view_load_html(m, html, strlen(html), NULL) == 0);
    // Nothing changes until the main loop takes the answer.
    assert(loaded_n == 0 && ui_view_heading_count(m) == 1);
    wait_loaded(1);
    assert(loaded_err == 0);
    assert(strcmp(ui_view_title(m), "New") == 0 && ui_view_heading_count(m) == 2);
    const char *text;
    assert(ui_view_heading(m, 1, NULL, &text, NULL) == 0 && strcmp(text, "Two") == 0);
    // Markdown too, and the page is drawn.
    assert(ui_view_load_markdown(m, "# Three\n", 8) == 0);
    wait_loaded(1);
    assert(loaded_err == 0 && ui_view_heading_count(m) == 1);
    repaint(m);
    assert(fake_count("text 6,6 ") >= 1);
    ui_exit();
}

static void test_load_bad_arguments(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    quiet(true);
    assert(ui_view_load_html(m, NULL, 1, NULL) == -1 && errno == EINVAL);
    assert(ui_view_load_markdown(NULL, "x", 1) == -1);
    quiet(false);
    assert(ui_view_load_html(m, NULL, 0, NULL) == 0);   // an empty page
    wait_loaded(1);
    assert(loaded_err == 0);
    ui_exit();
}

static void test_load_twice_shows_the_last(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    assert(ui_view_load_markdown(m, "# First\n", 8) == 0);
    assert(ui_view_load_markdown(m, "# Second\n\n## More\n", 18) == 0);
    // The first may be done already (and dropped on arrival) or still queued (dropped there):
    // either way one event, for the second.
    wait_loaded(1);
    assert(loaded_err == 0 && ui_view_heading_count(m) == 2);
    const char *text;
    ui_view_heading(m, 0, NULL, &text, NULL);
    assert(strcmp(text, "Second") == 0);
    ui_exit();
}

static void test_load_then_set_drops_the_load(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    assert(ui_view_load_markdown(m, "# Loaded\n", 9) == 0);
    set(m, "# Set\n");
    for (int i = 0; i < 200; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(loaded_n == 0);
    const char *text;
    ui_view_heading(m, 0, NULL, &text, NULL);
    assert(strcmp(text, "Set") == 0);
    ui_exit();
}

static void test_load_then_destroy(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    char *big = paragraphs(2000, "word");
    assert(ui_view_load_markdown(m, big, strlen(big)) == 0);
    free(big);
    ui_widget_destroy(m);
    for (int i = 0; i < 300; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(loaded_n == 0);
    // The worker still works for another view.
    ui_widget *m2 = ui_view_new(win, 0, 0, 100, 100, 0);
    ui_on(m2, UI_LOADED, on_loaded, NULL);
    assert(ui_view_load_markdown(m2, "# Again\n", 8) == 0);
    wait_loaded(1);
    assert(loaded_err == 0 && ui_view_heading_count(m2) == 1);
    ui_exit();
}

static void test_load_failure_keeps_page(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    set(m, "# Keep\n");
    void *(*saved)(void *, size_t) = ui__view_realloc;
    ui__view_realloc = failing_realloc;
    quiet(true);
    assert(ui_view_load_markdown(m, "# New\n", 6) == 0);
    wait_loaded(1);
    quiet(false);
    ui__view_realloc = saved;
    assert(loaded_err == ENOMEM);
    const char *text;
    assert(ui_view_heading_count(m) == 1);
    ui_view_heading(m, 0, NULL, &text, NULL);
    assert(strcmp(text, "Keep") == 0);
    ui_exit();
}

// The window was resized while the page was made: the layout is redone for the new size.
static void test_load_resized_meanwhile(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    char *text = paragraphs(40, "aaaa bbbb cccc dddd");
    assert(ui_view_load_markdown(m, text, strlen(text)) == 0);
    ui_widget_move(m, 0, 0, 100, 100);   // narrower: two lines a paragraph
    wait_loaded(1);
    assert(loaded_err == 0);
    ui_view_set_scroll(m, 1000000);
    int end = ui_view_scroll(m);
    set(m, text);                        // the same page laid out at once, for the new size
    ui_view_set_scroll(m, 1000000);
    assert(end > 0 && ui_view_scroll(m) == end);
    free(text);
    ui_exit();
}

// ---- Relayouts on the worker thread (18.16.5b) ----

// The scroll limit of the page: how tall it is laid out now.
static int page_end(ui_widget *m)
{
    ui_view_set_scroll(m, 1000000);
    int end = ui_view_scroll(m);
    ui_view_set_scroll(m, 0);
    return end;
}

static void drain(int rounds)
{
    for (int i = 0; i < rounds; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
}

// Resizes in a row end with the layout of the last size; the old layout shows until it arrives.
static void test_relayout_async_resize(void)
{
    char *text = paragraphs(40, "aaaa bbbb cccc dddd");
    ui_window *win;
    ui_widget *ref = setup(&win, 200, 100);
    ui_widget_move(ref, 0, 0, 100, 100);
    set(ref, text);
    int want = page_end(ref);       // the reference: laid out in the caller
    ui_exit();

    ui__view_async_min = 0;
    ui_widget *m = setup(&win, 200, 100);
    set(m, text);
    int wide = page_end(m);
    ui_widget_move(m, 0, 0, 100, 100);
    ui_widget_move(m, 0, 0, 150, 100);
    ui_widget_move(m, 0, 0, 100, 100);
    assert(page_end(m) == wide);    // not arrived yet: the old layout
    int end = wide;
    for (int i = 0; i < 5000 && end == wide; i++) {
        drain(1);
        end = page_end(m);
    }
    drain(50);                      // the answers of the earlier asks are dropped
    assert(want > wide && page_end(m) == want);
    ui__view_async_min = 32 * 1024;
    free(text);
    ui_exit();
}

// A new page or the view's death while a relayout runs: no crash, no leak.
static void test_relayout_async_then_replace_and_destroy(void)
{
    char *text = paragraphs(2000, "aaaa bbbb cccc dddd");
    ui__view_async_min = 0;
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, text);
    ui_widget_move(m, 0, 0, 100, 100);       // a relayout is asked
    set(m, "# New\n");                       // waits for it, then replaces the document
    assert(ui_view_heading_count(m) == 1);
    drain(100);
    assert(ui_view_heading_count(m) == 1);
    set(m, text);
    ui_widget_move(m, 0, 0, 200, 100);
    ui_widget_destroy(m);                    // waits for the worker too
    drain(100);
    ui__view_async_min = 32 * 1024;
    free(text);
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
    ui_view_set_scroll(m, 300);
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
    assert(ui_view_set_scroll(m, 100) == 0 && ui_view_scroll(m) == 0);
    // Tall: 30 paragraphs are 631 px with the margins; the view is 96, so the top reaches 535.
    char *s = paragraphs(30, "p");
    set(m, s);
    free(s);
    assert(ui_widget_visible(m->first));
    assert(ui_view_set_scroll(m, 100) == 0 && ui_view_scroll(m) == 100);
    assert(ui_view_set_scroll(m, 10000) == 0 && ui_view_scroll(m) == 535);
    assert(ui_view_set_scroll(m, -5) == 0 && ui_view_scroll(m) == 0);
    // 16.28d: a wheel step moves the pixels on the card and paints the strip scrolled in.
    assert(ui_dispatch() == 0);
    fake_clear();
    wheel(-1);
    assert(ui_view_scroll(m) == 42);
    assert(fake_count("scroll 0,42 c15") == 1);
    assert(fake_count("clip 2,56 180x42") >= 1);   // the strip: the last 42 rows of the view
    assert(fake_count("clip 2,2 180x96") == 1);    // only the scroll's own clip
    wheel(1);
    assert(ui_view_scroll(m) == 0);
    wheel(1);
    assert(ui_view_scroll(m) == 0);
    key(HID_DOWN, 0);
    assert(ui_view_scroll(m) == 14);
    key(HID_UP, 0);
    assert(ui_view_scroll(m) == 0);
    key(HID_PAGEDOWN, 0);
    assert(ui_view_scroll(m) == 82);
    key(HID_SPACE, 0);
    assert(ui_view_scroll(m) == 164);
    key(HID_PAGEUP, 0);
    assert(ui_view_scroll(m) == 82);
    key(HID_END, 0);
    assert(ui_view_scroll(m) == 535);
    key(HID_DOWN, 0);
    assert(ui_view_scroll(m) == 535);
    key(HID_HOME, 0);
    assert(ui_view_scroll(m) == 0);
    // The scrollbar's down arrow scrolls one line.
    click(190, 92);
    assert(ui_view_scroll(m) == 14);
    // A new text goes back to the top.
    set(m, "# x\n");
    assert(ui_view_scroll(m) == 0);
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
    int end = ui_view_scroll(m);
    key(HID_HOME, 0);
    assert(ui_view_scroll_to_anchor(m, "second") == 0);
    int second = ui_view_scroll(m);
    assert(second > 400 && second < end);
    assert(ui_view_scroll_to_anchor(m, "first") == 0 && ui_view_scroll(m) == 4);   // the layout margin
    assert(ui_view_scroll_to_anchor(m, "last") == 0 && ui_view_scroll(m) == end);   // clamped
    ui_view_set_scroll(m, 50);
    assert(ui_view_scroll_to_anchor(m, "nothing") == -1 && errno == ENOENT);
    assert(ui_view_scroll(m) == 50);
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
    ui_view_set_scroll(m, 10000);
    click(8, 86);
    assert(links == 3 && strcmp(last_link, "#far") == 0);
    ui_exit();
}

// 18.11.3a: links the program does not follow are drawn in another color.
static bool not_x(const char *target, void *user)
{
    (*(int *)user)++;
    return target[0] != 'x';
}

// Text draws of s in color c (the log's "text X,Y fF cC ... \"s\"").
static int drawn_in(const char *s, int c)
{
    int n = 0;
    char want[64];
    snprintf(want, sizeof want, "\"%s\"", s);
    for (const char *l = fake_log(); (l = strstr(l, "text ")) != NULL; l++) {
        const char *end = strchr(l, '\n');
        size_t len = end != NULL ? (size_t)(end - l) : strlen(l);
        char line[256];
        snprintf(line, sizeof line, "%.*s", (int)len, l);
        char cc[16];
        snprintf(cc, sizeof cc, " c%d ", c);
        if (strstr(line, want) != NULL && strstr(line, cc) != NULL)
            n++;
    }
    return n;
}

static void test_link_check(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 250, 100);
    int asked = 0;
    int on = ui_color(UI_COLOR_HIGHLIGHT), off = ui_color(UI_COLOR_TEXT_DISABLED);
    assert(on != off);
    set(m, "[aa](ok) [bb](xno)\n");
    repaint(m);
    assert(drawn_in("aa", on) == 1 && drawn_in("bb", on) == 1);   // no check: all active
    // Set after the page is shown: asked at once, one call per link.
    assert(ui_view_set_link_check(m, not_x, &asked) == 0 && asked == 2);
    repaint(m);
    assert(drawn_in("aa", on) == 1 && drawn_in("bb", off) == 1);
    // A new page is asked too; the inactive link still sends UI_LINK.
    set(m, "[bb](xno)\n");
    assert(asked == 3);
    click(8, 10);
    assert(links == 1 && strcmp(last_link, "xno") == 0);
    // Themed: the theme's link_off.
    ui_text_theme t = { .bg = 15, .fg = 0, .link = 1, .link_off = 12, .heading = 0, .code_bg = 7,
                        .dim = 5, .sel_bg = 3, .sel_fg = 15, .bold = -1, .italic = -1, .margin = 4 };
    strcpy(t.font, "0");
    assert(ui_view_set_theme(m, &t) == 0);
    repaint(m);
    assert(drawn_in("bb", 12) == 1);
    // NULL: every link active again.
    assert(ui_view_set_link_check(m, NULL, NULL) == 0);
    repaint(m);
    assert(drawn_in("bb", 1) == 1 && drawn_in("bb", 12) == 0);
    // Not a view.
    ui_widget *l = ui_label_new(win, 0, 0, 10, 10, "x");
    quiet(true);
    assert(ui_view_set_link_check(l, not_x, &asked) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

// A page laid out on the worker is checked before it is drawn.
static void test_link_check_load(void)
{
    ui_window *win;
    ui_widget *m = loading_setup(&win);
    int asked = 0;
    assert(ui_view_set_link_check(m, not_x, &asked) == 0 && asked == 0);   // no page yet
    const char *html = "<p><a href=\"ok\">aa</a> <a href=\"xno\">bb</a></p>";
    assert(ui_view_load_html(m, html, strlen(html), NULL) == 0);
    wait_loaded(1);
    assert(loaded_err == 0 && asked == 2);
    repaint(m);
    assert(drawn_in("bb", ui_color(UI_COLOR_TEXT_DISABLED)) == 1);
    assert(drawn_in("aa", ui_color(UI_COLOR_HIGHLIGHT)) == 1);
    ui_exit();
}

// 17.15g1: the link's modifiers and button.
static void test_link_modifiers(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "[a](#x) b\n\n[c](http://c)\n");
    click(8, 10);
    assert(links == 1 && last_mods == 0 && last_button == UI_BUTTON_LEFT);
    fake_press_mods(1, UI_BUTTON_LEFT, 8, 10, true, UI_MOD_CTRL);
    assert(ui_dispatch() == 0);
    fake_press_mods(1, UI_BUTTON_LEFT, 8, 10, false, UI_MOD_CTRL);
    assert(ui_dispatch() == 0);
    assert(links == 2 && last_mods == UI_MOD_CTRL && last_button == UI_BUTTON_LEFT);
    fake_press(1, UI_BUTTON_MIDDLE, 8, 32, true);
    assert(ui_dispatch() == 0);
    assert(links == 2);                     // follows on release
    fake_press(1, UI_BUTTON_MIDDLE, 8, 32, false);
    assert(ui_dispatch() == 0);
    assert(links == 3 && strcmp(last_link, "http://c") == 0 && last_button == UI_BUTTON_MIDDLE);
    fake_press(1, UI_BUTTON_MIDDLE, 8, 32, true);   // press on a link, release off it
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_MIDDLE, 100, 80, false);
    assert(ui_dispatch() == 0);
    assert(links == 3);
    key(HID_TAB, 0);
    key(HID_ENTER, 0);
    assert(links == 4 && last_mods == 0 && last_button == 0);
    key(HID_ENTER, UI_MOD_CTRL);
    assert(links == 5 && last_mods == UI_MOD_CTRL && last_button == 0);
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
    assert(fake_count("dotbox") == 0);       // no focus box yet
    key(HID_TAB, 0);
    repaint(m);
    assert(fake_count("dotbox") == 1);       // the focus box: dotted pixels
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
    assert(ui_view_scroll(m) > 300);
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
    assert(fake_count("dotbox") >= 2);    // and a focus box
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
    ui_view_set_scroll(m, 214);                          // block 10 at the top (4 + 10 * 21)
    assert(ui_view_scroll(m) == 214);
    ui_widget_move(m, 0, 0, 100, 100);                 // two lines per paragraph: 35 px a block
    assert(ui_view_scroll(m) == 354);
    ui_widget_move(m, 0, 0, 200, 100);
    assert(ui_view_scroll(m) == 214);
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
    assert(ui_view_scroll(m) == 0);
    fake_advance(50);
    assert(ui_dispatch() == 0);
    int s1 = ui_view_scroll(m);
    assert(s1 > 0);
    fake_advance(50);
    assert(ui_dispatch() == 0);
    assert(ui_view_scroll(m) > s1);
    release_at(10, 130);
    int s2 = ui_view_scroll(m);
    fake_advance(100);
    assert(ui_dispatch() == 0);
    assert(ui_view_scroll(m) == s2);                         // the timer is gone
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
    assert(ui_view_set_markdown(m, big, n + 1) == 0);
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


// 17.1c: ui_view_find selects the match, scrolls it in and steps through the matches.
static void test_find(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    assert(ui_view_find(m, "x", 0) == 0);                    // no text yet
    quiet(true);
    assert(ui_view_find(NULL, "x", 0) == -1 && errno == EINVAL);
    quiet(false);
    char *s = paragraphs(30, "word");
    s = realloc(s, strlen(s) + 32);
    strcat(s, "needle one\n\nneedle two\n");
    set(m, s);
    free(s);
    assert(ui_view_find(m, "", 0) == -1 && errno == EINVAL);
    assert(ui_view_find(m, NULL, 0) == -1 && errno == EINVAL);
    assert(ui_view_find(m, "word", 0x100) == -1 && errno == EINVAL);
    assert(ui_view_find(m, "absent", UI_FIND_WRAP) == 0 && ui_view_scroll(m) == 0);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);          // nothing selected
    // Already visible: no scroll.
    assert(ui_view_find(m, "word", 0) == 1 && ui_view_scroll(m) == 0);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("word");
    // Below the view: scrolls it in (a third from the top), then steps on.
    assert(ui_view_find(m, "needle", 0) == 1);
    assert(ui_view_scroll(m) > 0);
    int at1 = ui_view_scroll(m);
    assert(ui_view_find(m, "needle", 0) == 1);
    assert(ui_view_scroll(m) >= at1);
    assert(ui_view_find(m, "needle", 0) == 0);               // no more, no wrap
    assert(ui_view_find(m, "needle", UI_FIND_WRAP) == 1);
    assert(ui_view_scroll(m) == at1);
    // Backward from the first needle: the last "word".
    assert(ui_view_find(m, "needle", UI_FIND_UP) == 0);
    assert(ui_view_find(m, "word", UI_FIND_UP) == 1);
    // No selection: starts at the view's top (scrolled past the first paragraph).
    assert(ui_view_set_scroll(m, 105) == 0);
    click(10, 10);                                         // clears the selection
    assert(ui_view_find(m, "word", 0) == 1);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("word");
    assert(ui_view_scroll(m) == 105);                        // paragraph 5 (y 109) is the top line: fully in view, no scroll
    ui_exit();
}

// ---- Images (17.6c) ----

static int nreq;
static ui_view_image_req reqs[16];
static char req_src[16][32];
static int answer_w, answer_h;   // > 0: on_image answers at once with an FVB this size
static int answer_rc;

// An FVB file of w x h (blank pixels), malloc'd.
static uint8_t *fvb(int w, int h, size_t *n)
{
    *n = 9 + ((size_t)w * h + 1) / 2;
    uint8_t *b = calloc(1, *n);
    b[0] = 'F'; b[1] = 'B'; b[2] = 1;
    b[3] = (uint8_t)w; b[4] = (uint8_t)(w >> 8);
    b[5] = (uint8_t)h; b[6] = (uint8_t)(h >> 8);
    b[7] = 255;
    return b;
}

static int answer(ui_widget *m, int index, int w, int h)
{
    size_t n;
    uint8_t *b = fvb(w, h, &n);
    int rc = ui_view_set_image(m, index, b, n);
    free(b);
    return rc;
}

static void on_image(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    assert(event == UI_IMAGE);
    const ui_view_image_req *r = arg;
    assert(nreq < 16);
    reqs[nreq] = *r;
    snprintf(req_src[nreq], sizeof req_src[nreq], "%s", r->src);
    reqs[nreq].src = req_src[nreq];
    reqs[nreq].alt = NULL;
    nreq++;
    if (answer_w > 0)
        answer_rc = answer(w, r->index, answer_w, answer_h);
}

static ui_widget *setup_images(ui_window **win, int w, int h)
{
    ui_widget *m = setup(win, w, h);
    ui_on(m, UI_IMAGE, on_image, NULL);
    nreq = 0;
    answer_w = answer_h = 0;
    return m;
}

static void test_image_requests(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 200, 100);      // view 96 high
    char *fill = paragraphs(20, "text");               // 20 blocks of 21 px
    char *src = malloc(4096);
    snprintf(src, 4096, "![first](a.png)\n\n%s![b](b.png)\n\n%s![](c.png)\n", fill, fill);
    set(m, src);
    // Only the first is within reach: y 4, the view and one view height below.
    assert(nreq == 1);
    assert(reqs[0].index >= 0 && strcmp(reqs[0].src, "a.png") == 0);
    assert(reqs[0].max_w == 200 - 4 - 16 - 8 && reqs[0].max_h == 480);   // the bar shows
    // b is at y 4 + 21 * 21 = 445: asked once it is within 2 views of the top.
    ui_view_set_scroll(m, 200);
    assert(nreq == 1);
    ui_view_set_scroll(m, 300);
    assert(nreq == 2 && strcmp(reqs[1].src, "b.png") == 0 && reqs[1].index == reqs[0].index + 1);
    ui_view_set_scroll(m, 310);
    assert(nreq == 2);
    key(HID_END, 0);
    assert(nreq == 3 && strcmp(reqs[2].src, "c.png") == 0);
    key(HID_HOME, 0);
    assert(nreq == 3);                                 // each once
    // A new page: new indexes.
    set(m, "![x](x.png)\n");
    assert(nreq == 4 && reqs[3].index > reqs[2].index);
    free(fill);
    free(src);
    ui_exit();
}

static void test_image_answers(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 200, 100);
    // Answered in the callback: uploaded once, drawn at the page's start.
    answer_w = 40;
    answer_h = 20;
    fake_clear();
    set(m, "![a](a.png)\n\nafter\n");
    assert(nreq == 1 && answer_rc == 0);
    assert(fake_count("image alloc 0") == 1 && fake_count("upload 0 40x20") == 1);
    repaint(m);
    assert(fake_count("image 6,6 s0") == 1);
    assert(fake_count("\"[\"") == 0);
    assert(fake_count("text 6,33 f0") == 1);           // "after": 4 + 20 + 7, plus the bevel
    // Answered later, above the view's top block: that block stays at the top.
    answer_w = 0;
    char *fill = paragraphs(10, "text");
    char *src = malloc(1024);
    snprintf(src, 1024, "a\n\nb\n\n![p](p.png)\n\n%s", fill);
    set(m, src);
    assert(nreq == 2);
    ui_view_set_scroll(m, 4 + 5 * 21);                   // block 5 at the top
    assert(answer(m, reqs[1].index, 40, 30) == 0);
    assert(ui_view_scroll(m) == 4 + 5 * 21 + 16);        // the 14 px "[p]" line became 30
    // A second answer, or a failure after it: EINVAL.
    quiet(true);
    assert(answer(m, reqs[1].index, 40, 30) == -1 && errno == EINVAL);
    assert(ui_view_image_failed(m, reqs[1].index) == -1 && errno == EINVAL);
    assert(ui_view_image_failed(m, reqs[1].index + 1) == -1 && errno == EINVAL);
    assert(ui_view_image_failed(m, -1) == -1 && errno == EINVAL);
    quiet(false);
    free(fill);
    free(src);
    ui_exit();
}

static void test_image_failed_and_stale(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 200, 100);
    set(m, "![a](a.png)\n");
    assert(ui_view_image_failed(m, reqs[0].index) == 0);
    repaint(m);
    assert(fake_count("\"a\"") == 1 && fake_count("image ") == 0);   // "[a]" stays
    quiet(true);
    assert(answer(m, reqs[0].index, 10, 10) == -1 && errno == EINVAL);
    quiet(false);
    // A stale answer, after the page changed: ignored.
    set(m, "![b](b.png)\n");
    int old = reqs[1].index;
    set(m, "![c](c.png)\n");
    fake_clear();
    assert(answer(m, old, 10, 10) == 0 && ui_view_image_failed(m, old) == 0);
    assert(fake_count("upload") == 0);
    // Not an FVB: EINVAL, and the image may still be answered.
    quiet(true);
    assert(ui_view_set_image(m, reqs[2].index, "PNG......", 9) == -1 && errno == EINVAL);
    assert(ui_view_set_image(m, reqs[2].index, "FB", 2) == -1 && errno == EINVAL);
    quiet(false);
    assert(answer(m, reqs[2].index, 10, 10) == 0);
    ui_exit();
}

// 17.1h1: images with the same src on a page are asked once and share a slot.
static void test_image_shared(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 200, 100);
    set(m, "![a](x) ![b](y) ![c](x)\n");
    assert(nreq == 2 && strcmp(reqs[0].src, "x") == 0 && strcmp(reqs[1].src, "y") == 0);
    assert(reqs[1].index == reqs[0].index + 1);
    // The third image is not the first with its src: not answerable on its own.
    quiet(true);
    assert(answer(m, reqs[0].index + 2, 12, 12) == -1 && errno == EINVAL);
    assert(ui_view_image_failed(m, reqs[0].index + 2) == -1 && errno == EINVAL);
    quiet(false);
    fake_clear();
    assert(answer(m, reqs[0].index, 12, 12) == 0 && answer(m, reqs[1].index, 12, 12) == 0);
    assert(fake_count("image alloc") == 2 && fake_count("upload") == 2);
    repaint(m);
    assert(fake_count("image ") == 3 && fake_count(" s0") == 2 && fake_count(" s1") == 1);
    // The card forgot its images: one upload per slot.
    fake_clear();
    fake_wm(WM_EV_LOST, 0);
    assert(ui_dispatch() == 0);
    assert(fake_count("upload") == 2);
    // A new page frees each slot once.
    fake_clear();
    set(m, "plain\n");
    assert(fake_count("image free") == 2);
    // A failure shows every occurrence's own alt.
    set(m, "![a](x) ![b](x)\n");
    assert(nreq == 3 && ui_view_image_failed(m, reqs[2].index) == 0);
    repaint(m);
    assert(fake_count("\"a\"") == 1 && fake_count("\"b\"") == 1 && fake_count("image ") == 0);
    // The budget is charged once per src.
    set(m, "![a](x)\n\n![b](y)\n\n![c](x)\n\n![d](z)\n");
    assert(nreq == 6);
    assert(answer(m, reqs[3].index, 400, 400) == 0);   // 80000 bytes
    assert(answer(m, reqs[4].index, 400, 400) == 0);
    quiet(true);
    assert(answer(m, reqs[5].index, 400, 400) == -1 && errno == ENOSPC);
    quiet(false);
    ui_exit();
}

static void test_image_budget(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 200, 100);
    set(m, "![a](a)\n\n![b](b)\n\n![c](c)\n\n![d](d)\n");
    assert(nreq == 4);
    fake_clear();
    assert(answer(m, reqs[0].index, 400, 400) == 0);   // 80000 bytes each
    assert(answer(m, reqs[1].index, 400, 400) == 0);
    quiet(true);
    assert(answer(m, reqs[2].index, 400, 400) == -1 && errno == ENOSPC);   // 240000 > 192 KB
    quiet(false);
    assert(fake_count("upload") == 2);
    // The card refuses an upload: ENOSPC, the slot is given back.
    fake_upload_fail(ENOMEM);
    quiet(true);
    assert(answer(m, reqs[2].index, 1, 1) == -1);      // failed for good
    assert(answer(m, reqs[3].index, 10, 10) == -1 && errno == ENOSPC);
    quiet(false);
    assert(fake_count("image free 2") == 1);
    ui_exit();
}

static void test_image_link_lost_narrow(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 200, 100);
    answer_w = 300;
    answer_h = 20;
    set(m, "[![p](p.png)](http://u)\n");
    assert(answer_rc == 0);
    click(10, 10);
    assert(links == 1 && strcmp(last_link, "http://u") == 0);
    click(250, 10);                                    // right of the widget: nothing
    assert(links == 1);
    // Clipped at the text area's right edge: 2 + 196 - 4.
    repaint(m);
    assert(fake_count("clip 6,6 188x20") == 1 && fake_count("image 6,6 s0") == 1);
    // The card forgot its images: uploaded again, same slot, same size.
    fake_clear();
    fake_wm(WM_EV_LOST, 0);
    assert(ui_dispatch() == 0);
    assert(fake_count("upload 0 300x20") == 1 && fake_count("image alloc") == 0);
    // Narrower: nothing asked again, still clipped to the view.
    ui_widget_move(m, 0, 0, 100, 100);
    repaint(m);
    assert(nreq == 1);
    assert(fake_count("clip 6,6 88x20") == 1);
    // A new page and the destruction free the slots.
    fake_clear();
    set(m, "![q](q.png)\n");
    assert(fake_count("image free 0") == 1);
    fake_clear();
    ui_widget_destroy(m);
    assert(ui_dispatch() == 0);
    assert(fake_count("image free 1") == 1);
    ui_exit();
}

// ui_view_images_from_files (17.6d): real files from programs/tests (17.6a's fixtures).
// Runs the main loop until the fake card has seen `what` n times (at most 5 s): pictures given
// with ui_view_set_image_data arrive from the worker thread.
static void wait_count(const char *what, int n)
{
    for (int i = 0; i < 5000 && fake_count(what) < n; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(fake_count(what) == n);
}

static void test_images_from_files(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 300, 200);
    char dir[PATH_MAX];
    assert(realpath(FIX_DIR, dir) != NULL);     // path_resolve wants an absolute base
    assert(ui_view_images_from_files(m, dir) == 0);
    fake_clear();
    set(m, "![a](img.png)\n");
    wait_count("image alloc", 1);
    assert(fake_count("upload 0 ") == 1);
    // Missing file, a URL and an absolute path.
    fflush(stderr);
    fake_clear();
    set(m, "![gone](nope.png)\n\n![web](http://x/y.png)\n");
    assert(fake_count("image alloc") == 0);
    repaint(m);
    assert(fake_count("\"[\"") >= 2);
    fake_clear();
    char abs[PATH_MAX], md[PATH_MAX + 32];
    assert(realpath(FIX_DIR "/img.png", abs) != NULL);
    snprintf(md, sizeof md, "![abs](%s)\n", abs);
    assert(ui_view_images_from_files(m, "/nonexistent") == 0);
    set(m, md);
    wait_count("image alloc", 1);
    // Off: a new page's images stay [alt] and are not asked for.
    assert(ui_view_images_from_files(m, NULL) == 0);
    fake_clear();
    set(m, "![a](img.png)\n");
    assert(fake_count("image alloc") == 0);
    assert(ui_view_images_from_files(NULL, "x") == -1);
    ui_exit();
}

// ---- ui_view_set_image_data (18.16.6): the picture is converted on the worker ----

static uint8_t *read_fix(const char *name, size_t *n)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", FIX_DIR, name);
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    uint8_t *b = malloc(1 << 20);
    *n = fread(b, 1, 1 << 20, f);
    fclose(f);
    assert(*n > 0);
    return b;
}

// UI_IMAGE_DONE events seen (18.16.7a); fvb is checked in the callback (valid there only).
static struct { int index, w, h, err; bool has_fvb; } done[16];
static int ndone;
static ui_widget *done_reload;      // set: the callback loads another page (must not crash)

static void on_image_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    assert(event == UI_IMAGE_DONE);
    const ui_view_image_done *d = arg;
    assert(ndone < 16);
    done[ndone].index = d->index;
    done[ndone].w = d->w;
    done[ndone].h = d->h;
    done[ndone].err = d->err;
    done[ndone].has_fvb = d->fvb != NULL && d->n > 7 && ((const uint8_t *)d->fvb)[0] == 'F';
    assert((d->err == 0) == (d->fvb != NULL));
    ndone++;
    if (done_reload != NULL)
        ui_view_set_markdown(w, "reloaded\n", 9);
}

static void test_image_data(void)
{
    ui_window *win;
    ui_widget *m = setup_images(&win, 300, 200);
    size_t n;
    uint8_t *png = read_fix("img.png", &n);
    set(m, "![a](a.png)\n\n![b](b.png)\n\n![c](c.png)\n");
    assert(nreq == 3);
    fake_clear();
    ndone = 0;
    assert(ui_on(m, UI_IMAGE_DONE, on_image_done, NULL) == 0);
    // Several in a row all arrive; nothing is shown until the loop takes them.
    assert(ui_view_set_image_data(m, reqs[0].index, png, n) == 0);
    assert(ui_view_set_image_data(m, reqs[1].index, png, n) == 0);
    assert(fake_count("image alloc") == 0);
    // A second answer while it is converted: EINVAL.
    quiet(true);
    assert(ui_view_set_image_data(m, reqs[0].index, png, n) == -1 && errno == EINVAL);
    assert(ui_view_set_image_data(m, reqs[2].index, NULL, 0) == -1 && errno == EINVAL);
    assert(ui_view_set_image_data(m, 999, png, n) == -1 && errno == EINVAL);
    quiet(false);
    wait_count("image alloc", 2);
    // Answered for good now.
    quiet(true);
    assert(ui_view_set_image_data(m, reqs[0].index, png, n) == -1 && errno == EINVAL);
    quiet(false);
    // Bad bytes: one stderr line, the image fails, and a later answer is EINVAL.
    quiet(true);
    assert(ui_view_set_image_data(m, reqs[2].index, "not a picture", 13) == 0);
    for (int i = 0; i < 200; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    quiet(false);
    assert(fake_count("image alloc") == 2);
    // Three answers, three events: two good (size inside the box), one failed.
    assert(ndone == 3);
    for (int k = 0, good = 0, bad = 0; k < 3; k++) {
        if (done[k].err == 0) {
            good++;
            assert(done[k].has_fvb && done[k].w > 0 && done[k].h > 0 && done[k].w <= 300 && done[k].h <= 200);
            assert(done[k].index == reqs[0].index || done[k].index == reqs[1].index);
        } else {
            bad++;
            assert(!done[k].has_fvb && done[k].w == 0 && done[k].index == reqs[2].index);
        }
        assert(k < 2 || (good == 2 && bad == 1));
    }
    quiet(true);
    assert(ui_view_set_image_data(m, reqs[2].index, png, n) == -1 && errno == EINVAL);
    quiet(false);
    // A page changed before the answer arrives drops it.
    set(m, "![d](d.png)\n");
    int stale = reqs[nreq - 1].index;
    assert(ui_view_set_image_data(m, stale, png, n) == 0);
    set(m, "![e](e.png)\n");
    fake_clear();
    for (int i = 0; i < 300; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(fake_count("image alloc") == 0);
    assert(ndone == 3);                 // a dropped answer sends no event
    // Plain ui_view_set_image_failed answers send none either.
    assert(ui_view_image_failed(m, reqs[nreq - 1].index) == 0);
    assert(ndone == 3);
    // A callback that loads another page from inside the event does not crash.
    set(m, "![f](f.png)\n");
    done_reload = m;
    assert(ui_view_set_image_data(m, reqs[nreq - 1].index, png, n) == 0);
    for (int i = 0; i < 2000 && ndone < 4; i++) {
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    assert(ndone == 4 && done[3].err == 0);
    done_reload = NULL;
    set(m, "![g](g.png)\n");
    // Destroyed with a job queued: nothing leaks or crashes.
    assert(ui_view_set_image_data(m, reqs[nreq - 1].index, png, n) == 0);
    ui_widget_destroy(m);
    for (int i = 0; i < 300; i++) {     // the answer comes back and is dropped
        assert(ui_dispatch() == 0);
        usleep(1000);
    }
    free(png);
    ui_exit();
}

// ---- Code blocks scroll sideways (16.49) ----
//
// View 200x100 at (0, 0): the layout's width is 200 - 4 = 196, so the box spans page
// x 4..192 and its text area is 180 px (8..188) wide; a line of 60 cells is 420 px
// (content 240 px wider). The page origin is (2, 2): text area at widget x 10, y 10
// (page y 8); the bar strip at widget y 28..36; the thumb is 180*180/420 = 77 px long.

#define LONG60 "012345678901234567890123456789012345678901234567890123456789"
#define WIDE_MD "```\n" LONG60 "\n```\n"

static const char *text_x_line(int x, int y)
{
    static char out[40];
    snprintf(out, sizeof out, "text %d,%d f0", x, y);
    return out;
}

static void shift_wheel(int dir, int x, int y)
{
    fake_press_mods(1, dir > 0 ? FC_BUTTON_WHEEL_UP : FC_BUTTON_WHEEL_DOWN, x, y, true, UI_MOD_SHIFT);
    assert(ui_dispatch() == 0);
}

static void test_wide_code(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, WIDE_MD);
    repaint(m);
    assert(fake_count(text_x_line(10, 10)) == 1);
    // The bar: the track, then the thumb at the left end (x 10..87).
    char want[80];
    snprintf(want, sizeof want, "rect 10,28 180x8 c%d fill", ui_color(UI_COLOR_BEVEL_LIGHT));
    assert(fake_count(want) == 1);
    snprintf(want, sizeof want, "rect 10,28 77x8 c%d fill", ui_color(UI_COLOR_FACE));
    assert(fake_count(want) == 1);
    // Shift+wheel down scrolls 8 cells (56 px) right; up goes back; both clamp.
    shift_wheel(-1, 50, 20);
    repaint(m);
    assert(fake_count(text_x_line(10 - 56, 10)) == 1 && ui_view_scroll(m) == 0);
    shift_wheel(1, 50, 20);
    shift_wheel(1, 50, 20);
    repaint(m);
    assert(fake_count(text_x_line(10, 10)) == 1);
    for (int i = 0; i < 10; i++)
        shift_wheel(-1, 50, 20);
    repaint(m);
    assert(fake_count(text_x_line(10 - 240, 10)) == 1);
    snprintf(want, sizeof want, "rect 113,28 77x8 c%d fill", ui_color(UI_COLOR_FACE));   // thumb at the right end
    assert(fake_count(want) == 1);
    // Nothing is drawn outside the text area: every text draw is under a clip inside it.
    // (The clip log line before the text names the rectangle.)
    assert(strstr(fake_log(), "clip 10,10 180x14") != NULL);
    // The plain wheel scrolls the page (nothing to scroll here: stays 0) and keeps the offset.
    wheel(-1);
    repaint(m);
    assert(fake_count(text_x_line(10 - 240, 10)) == 1);
    // Click on the track left of the thumb pages back by the text area's width minus a cell.
    click(30, 32);
    repaint(m);
    assert(fake_count(text_x_line(10 - (240 - 173), 10)) == 1);    // x 30 is left of the thumb: back 173
    ui_exit();
}

static void test_wide_code_bar_mouse(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, "intro\n\n" "```\n" LONG60 "\n```\n");
    repaint(m);
    // The block's text is at page y 8 + 14 + 7 = 29 (widget y 31 after the intro paragraph);
    // find it from the log instead of computing.
    const char *t = strstr(fake_log(), "text 10,");
    assert(t != NULL);
    int ty = atoi(t + 8);
    // A press on the track right of the thumb pages forward: 180 - 7 = 173 px.
    int by = ty + 14 + 4 + 2;
    click(150, by);
    repaint(m);
    char want[40];
    snprintf(want, sizeof want, "text %d,%d f0", 10 - 173, ty);
    assert(fake_count(want) == 1);
    // The selection is not touched by bar clicks.
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);
    // Drag the thumb to the far left, then the far right.
    press_at(100, by, 0);                                      // the thumb is at x 84..161
    move_to(-50, by);
    release_at(-50, by);
    repaint(m);
    snprintf(want, sizeof want, "text %d,%d f0", 10, ty);
    assert(fake_count(want) == 1);
    press_at(40, by, 0);                                       // the thumb is at the left: x 10..87
    move_to(400, by);
    release_at(400, by);
    repaint(m);
    snprintf(want, sizeof want, "text %d,%d f0", 10 - 240, ty);
    assert(fake_count(want) == 1);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 0);
    // Shift+wheel over the paragraph scrolls the page, not the block.
    shift_wheel(-1, 50, 10);
    repaint(m);
    snprintf(want, sizeof want, "text %d,%d f0", 10 - 240, ty);
    assert(fake_count(want) == 1);
    ui_exit();
}

static void test_wide_code_select_and_find(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, WIDE_MD);
    // Scrolled right by 56 px (8 cells), the cell n is at widget x 10 + 7n - 56: x 31 is
    // the start of char 11 and x 80 the start of char 18.
    shift_wheel(-1, 50, 20);
    press_at(31, 15, 0);
    move_to(80, 15);
    release_at(80, 15);
    assert(ui_widget_edit(m, UI_EDIT_COPY) == 1);
    clip_is("1234567");
    // Copy takes whole lines, hidden part included.
    key(HID_A, UI_MOD_CTRL);
    key(HID_C, UI_MOD_CTRL);
    clip_is(LONG60);
    // set_text resets the offset.
    set(m, WIDE_MD);
    repaint(m);
    assert(fake_count(text_x_line(10, 10)) == 1);
    // Find a word in the hidden part: the block scrolls so the match starts a third in.
    assert(ui_view_find(m, "5555", 0) == 0);
    assert(ui_view_find(m, "5678", 0) == 1);                     // chars 5..8: visible, no scroll
    repaint(m);
    assert(fake_count(text_x_line(10, 10)) >= 1);              // twice: the match is redrawn selected
    for (int i = 0; i < 4; i++)                                // matches at 15, 25, 35, 45: hidden
        assert(ui_view_find(m, "5678", 0) == 1);
    repaint(m);
    // Match at char 45: x rel 315, a third in = 60 px: hx = 255, clamped to 240.
    assert(fake_count(text_x_line(10 - 240, 10)) >= 1);
    // A match already in view does not move the block: char 35 is at 245 - 240 = 5 px.
    assert(ui_view_find(m, "5678", UI_FIND_UP) == 1);
    repaint(m);
    assert(fake_count(text_x_line(10 - 240, 10)) >= 1);
    ui_exit();
}

static void test_wide_code_resize(void)
{
    ui_window *win;
    ui_widget *m = setup(&win, 200, 100);
    set(m, WIDE_MD);
    shift_wheel(-1, 50, 20);
    shift_wheel(-1, 50, 20);                                   // 112 px
    repaint(m);
    assert(fake_count(text_x_line(10 - 112, 10)) == 1);
    // Wider (text area 380 px): the block still needs 40 px; the offset is clamped to it.
    ui_widget_move(m, 0, 0, 400, 100);
    assert(ui_dispatch() == 0);
    repaint(m);
    assert(fake_count(text_x_line(10 - 40, 10)) == 1);
    // Wide enough for all of it (60 cells + padding): no bar, offset 0.
    ui_widget_move(m, 0, 0, 450, 100);
    assert(ui_dispatch() == 0);
    repaint(m);
    assert(fake_count(text_x_line(10, 10)) == 1);
    char want[80];
    snprintf(want, sizeof want, "c%d fill", ui_color(UI_COLOR_BEVEL_LIGHT));
    assert(fake_count(want) == 0);
    // Narrower again: the bar is back, at the start.
    ui_widget_move(m, 0, 0, 200, 100);
    assert(ui_dispatch() == 0);
    repaint(m);
    assert(fake_count(text_x_line(10, 10)) == 1 && fake_count(want) == 1);
    ui_exit();
}

// ---- Form fields (17.3f) ----

static int forms;
static char form_action[64], form_method[8], form_data[512];

static void on_form(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)user;
    assert(event == UI_FORM);
    const ui_view_submit *s = arg;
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
    assert(ui_view_set_html(m, page, strlen(page), NULL) == 0);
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
    ui_widget *m = ui_view_new(win, 0, 0, 380, 200, 0);
    ui_widget *after = ui_button_new(win, 100, 250, 60, 20, "After");
    ui_on(m, UI_LINK, on_link, NULL);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    const char *page = "<p><a href=\"one\">l1</a> <input name=a> <input type=checkbox name=c>"
                       " <a href=\"two\">l2</a> <input name=d disabled> <input name=e></p>";
    assert(ui_view_set_html(m, page, strlen(page), NULL) == 0);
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
    assert(ui_view_set_html(w, "<p>done</p>", 11, NULL) == 0);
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
    ui_view_set_scroll(m, 100000);
    assert(!last->hidden);
    int sc = ui_view_scroll(m);
    ui_rect r = ui__abs_rect(last);
    assert(r.y >= 2 && r.y + r.h <= 2 + 246 && r.x == 2 + 4);   // inside the view, at the page's margin
    ui_view_set_scroll(m, sc - 7);
    assert(ui__abs_rect(last).y == r.y + 7);                     // moved with the page
    ui_view_set_scroll(m, 0);
    assert(last->hidden);
    // Tab shows a field that is out of view.
    ui_widget_focus(m);
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(last) && ui_view_scroll(m) > 0 && !last->hidden);
    // A new page destroys the widgets of the old one.
    assert(count_fields(m) == 2);
    assert(ui_view_set_html(m, "<input name=n>", 14, NULL) == 0);
    ui_dispatch();
    assert(count_fields(m) == 1 && ui_view_scroll(m) == 0);
    assert(ui_view_set_markdown(m, "plain", 5) == 0);
    ui_dispatch();
    assert(count_fields(m) == 0);
    // Submitting from the callback may replace the page (the browser does).
    const char *f = "<form><input name=a><input type=submit></form>";
    assert(ui_view_set_html(m, f, strlen(f), NULL) == 0);
    ui_on(m, UI_FORM, replace_page, NULL);
    click_widget(field_of(m, 1));
    ui_dispatch();
    assert(count_fields(m) == 0 && ui_view_set_markdown(m, "x", 1) == 0);
    ui_exit();
}

int main(void)
{
    test_wide_code();
    test_wide_code_bar_mouse();
    test_wide_code_select_and_find();
    test_wide_code_resize();
    test_images_from_files();
    test_image_data();
    test_image_requests();
    test_image_answers();
    test_image_failed_and_stale();
    test_image_shared();
    test_image_budget();
    test_image_link_lost_narrow();
    test_find();
    test_creation_and_misuse();
    test_fit();
    test_headings();
    test_failure_keeps_page();
    test_load_shows_the_page();
    test_load_bad_arguments();
    test_load_twice_shows_the_last();
    test_load_then_set_drops_the_load();
    test_load_then_destroy();
    test_load_failure_keeps_page();
    test_load_resized_meanwhile();
    test_relayout_async_resize();
    test_relayout_async_then_replace_and_destroy();
    test_styles();
    test_paint_skips_far_fragments();
    test_scroll();
    test_anchor();
    test_mouse_links();
    test_link_check();
    test_link_check_load();
    test_link_modifiers();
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
    test_form_widgets_and_submit();
    test_form_enter_and_typing();
    test_form_multipart_and_disabled();
    test_form_radio_groups_and_reset();
    test_form_tab_order();
    test_form_scroll_and_replace();
    printf("test_ui_view: all passed\n");
    return 0;
}
