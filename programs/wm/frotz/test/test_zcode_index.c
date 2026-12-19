// Host test for zcode_index.c and zpick.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "zcode_index.h"
#include "zpick.h"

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
    zi_entry e[8];
    const char *text =
        "# comment\n"
        "\n"
        "zork1.z3 Zork I: The Great Underground Empire\n"
        "  905.z5\t9:05  \r\n"
        "lonely.z5\n"
        "shade.z5 Shade\n";
    nbad = 0;
    int n = zi_parse(text, e, 8, on_bad, NULL);
    CHECK(n == 3);
    CHECK(!strcmp(e[0].file, "zork1.z3") && !strcmp(e[0].title, "Zork I: The Great Underground Empire"));
    CHECK(!strcmp(e[1].file, "905.z5") && !strcmp(e[1].title, "9:05"));
    CHECK(!strcmp(e[2].file, "shade.z5") && !strcmp(e[2].title, "Shade"));
    CHECK(nbad == 1 && bad_lines[0] == 5);                 // too few fields
    CHECK(!strcmp(zi_title(e, n, "shade.z5"), "Shade"));
    CHECK(zi_title(e, n, "nope.z5") == NULL);
    // no trailing newline, and a full table
    nbad = 0;
    CHECK(zi_parse("a.z5 A\nb.z5 B\nc.z5 C", e, 2, on_bad, NULL) == 2 && nbad == 1 && bad_lines[0] == 3);
    CHECK(zi_parse("", e, 8, on_bad, NULL) == 0);
    char big[200];
    memset(big, 'x', sizeof big);
    big[sizeof big - 1] = '\0';
    char line[600];
    snprintf(line, sizeof line, "%s.z5 T\nf.z5 %s\n", big, big);
    nbad = 0;
    CHECK(zi_parse(line, e, 8, on_bad, NULL) == 0 && nbad == 2);   // name and title too long
}

static void test_ext(void)
{
    CHECK(zi_is_story("a.z1") && zi_is_story("a.z5") && zi_is_story("a.Z8") && zi_is_story("a.ZBLORB"));
    CHECK(zi_is_story("a.zlb") && zi_is_story("x.y.z3"));
    CHECK(!zi_is_story("a.z0") && !zi_is_story("a.z9") && !zi_is_story("a.z55") && !zi_is_story("a.txt"));
    CHECK(!zi_is_story("z5") && !zi_is_story(".z5") && !zi_is_story("a."));
}

static void write_file(const char *dir, const char *name, const char *text)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static void test_scan(void)
{
    char dir[] = "/tmp/zpickXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    write_file(dir, "b.z5", "x");
    write_file(dir, "a.z3", "x");
    write_file(dir, "c.zblorb", "x");
    write_file(dir, "notes.txt", "x");
    zi_entry e[ZPICK_MAX];
    int n = zpick_scan(dir, e, ZPICK_MAX);          // no index: the file names, sorted
    CHECK(n == 3 && !strcmp(e[0].title, "a.z3") && !strcmp(e[1].title, "b.z5") && !strcmp(e[2].title, "c.zblorb"));
    write_file(dir, "zcode.txt", "b.z5 Alpha\na.z3 Zulu\nbroken\n");
    n = zpick_scan(dir, e, ZPICK_MAX);              // titled, sorted by title; c has none
    CHECK(n == 3 && !strcmp(e[0].file, "b.z5") && !strcmp(e[0].title, "Alpha"));
    CHECK(!strcmp(e[1].file, "c.zblorb") && !strcmp(e[1].title, "c.zblorb") && !strcmp(e[2].title, "Zulu"));
    CHECK(zpick_scan(dir, e, 2) == 2);              // the table's size caps the list
    CHECK(zpick_scan("/tmp/zpick-no-such-dir", e, ZPICK_MAX) == -1);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd) != 0)
        printf("note: could not remove %s\n", dir);
}

int main(void)
{
    test_parse();
    test_ext();
    test_scan();
    printf("test_zcode_index: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
