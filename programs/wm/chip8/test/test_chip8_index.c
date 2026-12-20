// Host test for chip8_index.c: the chip8.txt parser and the folder scan.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "chip8_cpu.h"
#include "chip8_index.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int bad_lines[16], nbad;
static void on_bad(int line, const char *why, void *user)
{
    (void)why; (void)user;
    if (nbad < 16)
        bad_lines[nbad++] = line;
}

static void test_parse(void)
{
    ci_entry e[8];
    const char *text =
        "# comment\n"
        "\n"
        "pong.ch8 chip8 15 - Pong 1.1\n"
        "sky.xo8 xochip 1000 +memory,-clip   Skyward: the game\r\n"
        "plain.ch8 - - - Plain\n"
        "badmode.ch8 foo 15 - Bad\n"
        "badipf.ch8 chip8 0 - Bad\n"
        "badipf2.ch8 chip8 x - Bad\n"
        "badq.ch8 chip8 15 +nope X\n"
        "short.ch8 chip8 15\n"
        "notitle.ch8 chip8 15 -\n"
        "last.sc8 schip 30 -vblank Last";
    nbad = 0;
    int n = ci_parse(text, e, 8, on_bad, NULL);
    CHECK(n == 4);
    CHECK(!strcmp(e[0].file, "pong.ch8") && e[0].mode == CH8_CHIP8 && e[0].ipf == 15 && !e[0].quirks[0] && !strcmp(e[0].title, "Pong 1.1"));
    CHECK(!strcmp(e[1].title, "Skyward: the game") && e[1].mode == CH8_XOCHIP && e[1].ipf == 1000 && !strcmp(e[1].quirks, "+memory,-clip"));
    CHECK(e[2].mode == -1 && e[2].ipf == 0 && !e[2].quirks[0] && !strcmp(e[2].title, "Plain"));
    CHECK(!strcmp(e[3].file, "last.sc8") && e[3].mode == CH8_SCHIP && !strcmp(e[3].quirks, "-vblank"));
    CHECK(nbad == 6 && bad_lines[0] == 6 && bad_lines[1] == 7 && bad_lines[2] == 8 && bad_lines[3] == 9 && bad_lines[4] == 10 && bad_lines[5] == 11);
    CHECK(ci_find(e, n, "plain.ch8") == &e[2] && ci_find(e, n, "nope.ch8") == NULL);
    nbad = 0;
    CHECK(ci_parse("a.ch8 - - - A\nb.ch8 - - - B", e, 1, on_bad, NULL) == 1 && nbad == 1 && bad_lines[0] == 2);
    CHECK(ci_parse("", e, 8, on_bad, NULL) == 0);
}

static void test_helpers(void)
{
    char msg[64];
    unsigned q = 0;
    CHECK(ci_apply_quirks("+vfreset,+jump", &q, msg, sizeof msg) == NULL && q == (1u | 32u));
    CHECK(ci_apply_quirks("-vfreset", &q, msg, sizeof msg) == NULL && q == 32u);
    CHECK(ci_apply_quirks("bogus", &q, msg, sizeof msg) != NULL);
    CHECK(ci_apply_quirks("+bogus", &q, msg, sizeof msg) != NULL && strstr(msg, "bogus"));
    CHECK(ci_mode_named("schip") == CH8_SCHIP && ci_mode_named("x") == -1);
    CHECK(ci_mode_of_path("a/b.SC8") == CH8_SCHIP && ci_mode_of_path("b.xo8") == CH8_XOCHIP && ci_mode_of_path("b.ch8") == CH8_CHIP8);
    CHECK(ci_is_rom("a.ch8") && ci_is_rom("A.SC8") && ci_is_rom("x.y.xo8") && !ci_is_rom("a.txt") && !ci_is_rom(".ch8") && !ci_is_rom("chip8"));
}

static void write_file(const char *dir, const char *name, const char *text)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static void test_scan(void)
{
    char dir[] = "/tmp/chip8idxXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    write_file(dir, "b.ch8", "x");
    write_file(dir, "a.sc8", "x");
    write_file(dir, "notes.txt", "x");
    ci_entry e[CI_MAX];
    int n = ci_scan(dir, e, CI_MAX);                 // no index: the file names, sorted
    CHECK(n == 2 && !strcmp(e[0].title, "a.sc8") && !strcmp(e[1].title, "b.ch8") && e[0].mode == -1);
    write_file(dir, "chip8.txt", "b.ch8 chip8 7 - Alpha\na.sc8 - - - Zulu\nbroken\n");
    n = ci_scan(dir, e, CI_MAX);
    CHECK(n == 2 && !strcmp(e[0].file, "b.ch8") && !strcmp(e[0].title, "Alpha") && e[0].ipf == 7 && !strcmp(e[1].title, "Zulu"));
    CHECK(ci_scan(dir, e, 1) == 1);
    CHECK(ci_scan("/tmp/chip8idx-no-such-dir", e, CI_MAX) == -1);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd) != 0)
        printf("note: could not remove %s\n", dir);
}

int main(void)
{
    test_parse();
    test_helpers();
    test_scan();
    printf("test_chip8_index: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
