// Host tests for font names (sdk/ui/ui_font.c, task 18.5.2b) against the fake window manager.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_font.h"
#include "ui_internal.h"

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

static char dir[64];

// Writes a file in dir; an FVF header of a w x h font with no ranges when w >= 0.
static char *put(const char *name, const void *data, size_t n)
{
    char *path = malloc(128);
    snprintf(path, 128, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    assert(f != NULL && fwrite(data, 1, n, f) == n);
    fclose(f);
    return path;
}

static char *put_fvf(const char *name, int w, int h)
{
    uint8_t b[13] = { 'F', 'F', 1, 0, (uint8_t)w, (uint8_t)h, 16, 0, 0, 0, '?', 0, 0 };
    return put(name, b, sizeof b);
}

static void setup(void)
{
    fake_reset();
    assert(ui_init() == 0);
}

static void test_names(void)
{
    char s[64];
    assert(ui_font_display_name("0", s, sizeof s) == 0 && strcmp(s, "Fortuna 7x14") == 0);
    assert(ui_font_display_name("4", s, sizeof s) == 0 && strcmp(s, "Tiny5 6x9") == 0);
    assert(ui_font_display_name("/sys/fonts/terminus-10x20.fvf", s, sizeof s) == 0);
    assert(strcmp(s, "Terminus 10x20") == 0);
    char *p = put_fvf("my.fvf", 7, 12);   // no size in the name: read from the header
    assert(ui_font_display_name(p, s, sizeof s) == 0 && strcmp(s, "My 7x12") == 0);
    assert(ui_font_display_name("/nowhere/odd.fvf", s, sizeof s) == 0 && strcmp(s, "Odd") == 0);
    assert(ui_font_display_name("0", s, 5) == 0 && strcmp(s, "Fort") == 0);   // truncated
    quiet(true);
    assert(ui_font_display_name(NULL, s, sizeof s) == -1 && errno == EINVAL);
    assert(ui_font_display_name("0", s, 0) == -1 && errno == EINVAL);
    quiet(false);
    free(p);
}

static void test_load(void)
{
    setup();
    assert(ui_font_load("0") == 0 && ui_font_load("4") == 4);
    quiet(true);
    assert(ui_font_load("5") == -1 && errno == EINVAL);
    assert(ui_font_load("fixed.fvf") == -1 && errno == EINVAL);   // not absolute
    assert(ui_font_load(NULL) == -1 && errno == EINVAL);
    assert(ui_font_load("/nowhere/x.fvf") == -1 && errno == ENOENT);
    quiet(false);

    char *good = put_fvf("good-6x10.fvf", 6, 10);
    int slot = ui_font_load(good);
    assert(slot == 8);
    assert(fake_count("font alloc 8") == 1 && fake_count("upload 8 ") == 1);
    assert(ui_font_load(good) == 8 && fake_count("font alloc") == 1);   // once per path
    int w = 0, h = 0;
    assert(ui_font_cell(8, &w, &h) == 0 && w == 6 && h == 10);
    assert(ui_font_cell(2, &w, &h) == 0 && w == 8 && h == 16);
    quiet(true);
    assert(ui_font_cell(9, &w, &h) == -1 && errno == EINVAL);
    assert(ui_font_cell(5, &w, &h) == -1 && errno == EINVAL);
    quiet(false);

    // A widget takes the loaded slot and measures with it.
    ui_window *win = ui_window_new("T", 200, 100, 0);
    assert(win != NULL);
    ui_widget *l = ui_label_new(win, 0, 0, 0, 0, "abc");
    assert(l != NULL && ui_widget_set_font(l, 8) == 0);
    assert(ui_text_width(l, "abcd") == 24 && ui_font_height(l) == 10);
    quiet(true);
    assert(ui_widget_set_font(l, 9) == -1 && errno == EINVAL);
    quiet(false);

    // The card forgot its fonts: uploaded again, same slot.
    fake_clear();
    fake_wm(WM_EV_LOST, 0);
    assert(ui_dispatch() == 0);
    assert(fake_count("upload 8 ") == 1 && fake_count("font alloc") == 0);

    ui_exit();
    free(good);
}

static void test_bad_files(void)
{
    setup();
    quiet(true);
    uint8_t magic[13] = { 'X', 'F', 1, 0, 6, 10, 16, 0, 0, 0, '?', 0, 0 };
    char *p = put("badmagic.fvf", magic, sizeof magic);
    assert(ui_font_load(p) == -1 && errno == EINVAL);
    free(p);
    p = put("short.fvf", "FF\1\0\6\12", 6);
    assert(ui_font_load(p) == -1 && errno == EINVAL);
    free(p);
    p = put_fvf("zerow.fvf", 0, 10);
    assert(ui_font_load(p) == -1 && errno == EINVAL);
    free(p);
    p = put_fvf("zeroh.fvf", 6, 0);
    assert(ui_font_load(p) == -1 && errno == EINVAL);
    free(p);
    uint8_t ranges[13] = { 'F', 'F', 1, 0, 6, 10, 16, 0, 3, 0, '?', 0, 0 };   // 3 ranges promised, none there
    p = put("ranges.fvf", ranges, sizeof ranges);
    assert(ui_font_load(p) == -1 && errno == EINVAL);
    free(p);
    p = put("empty.fvf", "", 0);
    assert(ui_font_load(p) == -1 && errno == EINVAL);
    free(p);
    quiet(false);
    assert(fake_count("font alloc") == 0);

    // The card refuses: the slot is not kept.
    p = put_fvf("ok-6x10.fvf", 6, 10);
    quiet(true);
    fake_upload_fail(ENOMEM);
    assert(ui_font_load(p) == -1 && errno == ENOMEM);
    assert(fake_count("font free 8") == 1);
    fake_font_fail(ENOSPC);
    assert(ui_font_load(p) == -1 && errno == ENOSPC);
    quiet(false);
    assert(ui_font_load(p) >= 8);   // and works afterwards
    free(p);
    ui_exit();
}

static void test_table_full(void)
{
    setup();
    char name[32];
    for (int i = 0; i < 8; i++) {
        snprintf(name, sizeof name, "f%d-6x10.fvf", i);
        char *p = put_fvf(name, 6, 10);
        assert(ui_font_load(p) == 8 + i);
        free(p);
    }
    char *p = put_fvf("ninth-6x10.fvf", 6, 10);
    quiet(true);
    assert(ui_font_load(p) == -1 && errno == ENOSPC);
    quiet(false);
    free(p);
    ui_exit();
}

static void test_list(void)
{
    char names[40][UI_FONT_NAME_MAX];
    int n = ui_font_list(names, 40);
    assert(n >= 5);
    for (int i = 0; i < 5; i++)
        assert(names[i][0] == '0' + i && names[i][1] == '\0');
    for (int i = 5; i + 1 < n; i++)   // each folder sorted; /sys before /sd
        if (strncmp(names[i], names[i + 1], 9) == 0)
            assert(strcmp(names[i], names[i + 1]) < 0);
    assert(ui_font_list(names, 3) == 3);
}

// The shipped Terminus files (programs/fonts, made by kernel/tools/make-terminus.py): well formed, and with
// the punctuation text from the Internet uses, not just Latin-1.
static void test_shipped_terminus(const char *file, int w, int h)
{
    char path[512];
    const char *slash = strrchr(__FILE__, '/');
    snprintf(path, sizeof path, "%.*s/../../../programs/fonts/%s",
             slash != NULL ? (int)(slash - __FILE__) : 1, slash != NULL ? __FILE__ : ".", file);
    static uint8_t b[128 * 1024];
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    assert(n > 13 && n < sizeof b && memcmp(b, "FF\1\0", 4) == 0);
    assert(b[4] == w && b[5] == h);
    size_t columns = b[6] | b[7] << 8, ranges = b[8], chars = 0;
    static const uint32_t wanted[] = { '?', 'A', 0xE9, 0x2013, 0x2014, 0x2018, 0x2019,
                                       0x201C, 0x201D, 0x2022, 0x2026, 0x20AC };
    bool found[sizeof wanted / sizeof wanted[0]] = { false };
    uint32_t next = 0;
    for (size_t i = 0; i < ranges; i++) {
        const uint8_t *r = b + 13 + 6 * i;
        uint32_t first = r[0] | r[1] << 8 | r[2] << 16 | (uint32_t)r[3] << 24;
        uint32_t count = r[4] | r[5] << 8;
        assert(count > 0 && first >= next);   // sorted, no overlap
        next = first + count;
        chars += count;
        for (size_t k = 0; k < sizeof wanted / sizeof wanted[0]; k++)
            found[k] |= wanted[k] >= first && wanted[k] < next;
    }
    for (size_t k = 0; k < sizeof wanted / sizeof wanted[0]; k++)
        assert(found[k]);
    size_t stride = (columns * (size_t)w + 7) / 8;
    assert(n == 13 + 6 * ranges + (chars + columns - 1) / columns * (size_t)h * stride);
}

int main(void)
{
    snprintf(dir, sizeof dir, "/tmp/uifont.XXXXXX");
    assert(mkdtemp(dir) != NULL);
    test_names();
    test_load();
    test_bad_files();
    test_table_full();
    test_list();
    test_shipped_terminus("terminus-6x12.fvf", 6, 12);
    test_shipped_terminus("terminus-10x20.fvf", 10, 20);
    char cmd[96];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    (void)!system(cmd);
    puts("test_ui_font: ok");
    return 0;
}
