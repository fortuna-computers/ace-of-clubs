#include "chip8_pick.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <game.h>

#define KEY_PAGEUP 0x4B             // USB HID usage codes, like GAME_KEY_*
#define KEY_PAGEDOWN 0x4E
#define ROWS 15
#define ROW_H 14
#define TOP 18

static struct {
    char dir[160], parent[160];     // parent: the list to go back to, "" at the top
    ci_entry e[CI_MAX];
    int n;                          // ROMs; a "Tests..." line follows when has_tests
    bool has_tests;
    int sel, first;
    int dirty;                      // frames left to paint: 2 after a change (two buffers)
} p;

static int lines(void)
{
    return p.n + (p.has_tests ? 1 : 0);
}

static bool load(const char *dir)
{
    int n = ci_scan(dir, p.e, CI_MAX);
    if (n < 0) {
        fprintf(stderr, "chip8: %s: %s\n", dir, strerror(errno));
        return false;
    }
    p.n = n;
    snprintf(p.dir, sizeof p.dir, "%s", dir);
    char tests[200];
    struct stat st;
    snprintf(tests, sizeof tests, "%s/tests", dir);
    p.has_tests = p.parent[0] == '\0' && stat(tests, &st) == 0 && S_ISDIR(st.st_mode);
    p.sel = p.first = 0;
    p.dirty = 2;
    return true;
}

bool pick_open(const char *dir)
{
    p.parent[0] = '\0';
    return load(dir);
}

void pick_expose(void)
{
    p.dirty = 2;
}

void pick_draw(void)
{
    if (p.dirty <= 0)
        return;
    p.dirty--;
    game_clear(0);
    game_text(2, 2, 0, 10, GAME_TRANSPARENT, "CHIP-8: Enter plays, Esc leaves");
    if (lines() == 0)
        game_text(2, TOP, 0, 15, GAME_TRANSPARENT, "No ROMs here.");
    for (int r = 0; r < ROWS && p.first + r < lines(); r++) {
        int k = p.first + r, y = TOP + r * ROW_H;
        bool sel = k == p.sel;
        const char *text = k < p.n ? p.e[k].title : "Tests...";
        if (sel)
            game_rect(0, y, GAME_W, ROW_H, 15, true);
        game_text(4, y, 0, sel ? 0 : 15, GAME_TRANSPARENT, text);
    }
}

static void select_row(int k)
{
    int total = lines();
    if (total == 0)
        return;
    p.sel = k < 0 ? 0 : k >= total ? total - 1 : k;
    if (p.sel < p.first)
        p.first = p.sel;
    if (p.sel >= p.first + ROWS)
        p.first = p.sel - ROWS + 1;
    p.dirty = 2;
}

pick_result pick_key(int key, char *path, size_t size, const ci_entry **entry)
{
    if (key == GAME_KEY_UP) {
        select_row(p.sel - 1);
    } else if (key == GAME_KEY_DOWN) {
        select_row(p.sel + 1);
    } else if (key == KEY_PAGEUP) {
        select_row(p.sel - ROWS);
    } else if (key == KEY_PAGEDOWN) {
        select_row(p.sel + ROWS);
    } else if (key == GAME_KEY_ENTER && lines() > 0) {
        if (p.sel < p.n) {
            snprintf(path, size, "%s/%s", p.dir, p.e[p.sel].file);
            *entry = &p.e[p.sel];
            return PICK_RUN;
        }
        char sub[200];
        snprintf(sub, sizeof sub, "%s/tests", p.dir);
        char back[160];
        snprintf(back, sizeof back, "%s", p.dir);
        snprintf(p.parent, sizeof p.parent, "%s", back);
        if (!load(sub))
            p.parent[0] = '\0';
    } else if (key == GAME_KEY_ESCAPE) {
        if (p.parent[0] == '\0')
            return PICK_QUIT;
        char back[160];
        snprintf(back, sizeof back, "%s", p.parent);
        p.parent[0] = '\0';
        load(back);
    }
    return PICK_NONE;
}
