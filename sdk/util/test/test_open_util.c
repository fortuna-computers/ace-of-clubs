// Host test for open_util.c.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "open_util.h"
#include "ui_fileicons.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char root[128];

static char *P(const char *rel)   // root + rel, in a rotating buffer
{
    static char buf[8][512];
    static int k;
    char *b = buf[k++ & 7];
    snprintf(b, 512, "%s/%s", root, rel);
    return b;
}

static void test_open(void)
{
    const unsigned char elf[] = { 0x7f, 'E', 'L', 'F', 1, 0 };
    const unsigned char bin[] = { 1, 2, 0, 3 };
    const unsigned char txt[] = "hello";
    CHECK(open_with("a.txt", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("README.MD", txt, 5, false, false) == OPEN_MDVIEW && open_with("a.md", bin, 4, false, false) == OPEN_MDVIEW);
    CHECK(!strcmp(open_prog(OPEN_MDVIEW), "/sys/wm/mdview"));
    CHECK(open_with("a.wav", bin, 4, false, false) == OPEN_PLAYER && open_with("B.WAV", txt, 5, false, false) == OPEN_PLAYER);
    CHECK(open_with("a.mp3", bin, 4, false, false) == OPEN_PLAYER && open_with("B.MP3", txt, 5, false, false) == OPEN_PLAYER);
    CHECK(open_with("song.mod", bin, 4, false, false) == OPEN_PLAYER && open_with("S.MOD", txt, 5, false, false) == OPEN_PLAYER);
    CHECK(open_with("song.xm", bin, 4, false, false) == OPEN_PLAYER && open_with("S.XM", txt, 5, false, false) == OPEN_PLAYER);
    CHECK(ui_file_kind_of("a.mp3", false) == UI_FILE_AUDIO && ui_file_kind_of("A.WAV", false) == UI_FILE_AUDIO);
    CHECK(ui_file_kind_of("s.xm", false) == UI_FILE_AUDIO && ui_file_kind_of("s.mod", false) == UI_FILE_AUDIO);
    CHECK(ui_file_kind_of("a.txt", false) == UI_FILE_TEXT && ui_file_kind_of("noext", false) == UI_FILE_TEXT);
    CHECK(ui_file_kind_of("a.PNG", false) == UI_FILE_IMAGE && ui_file_kind_of("a.fvb.gz", false) == UI_FILE_IMAGE);
    CHECK(ui_file_kind_of("a.md", false) == UI_FILE_DOCUMENT && ui_file_kind_of("a.z5", false) == UI_FILE_STORY);
    CHECK(ui_file_kind_of("a.ch8", false) == UI_FILE_ROM && ui_file_kind_of("x", true) == UI_FILE_PROGRAM);
    CHECK(ui_file_kind_of("a.png", true) == UI_FILE_PROGRAM);   // an execute bit wins over the name
    CHECK(!strcmp(open_prog(OPEN_PLAYER), "/sys/wm/player"));
    CHECK(open_with("zork1.z3", bin, 4, false, false) == OPEN_FROTZ && open_with("a.Z5", bin, 4, false, false) == OPEN_FROTZ);
    CHECK(open_with("a.z8", txt, 5, false, false) == OPEN_FROTZ && open_with("A.ZBLORB", bin, 4, false, false) == OPEN_FROTZ);
    CHECK(open_with("a.zlb", bin, 4, false, false) == OPEN_FROTZ && open_with("a.z9", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("z5", bin, 4, false, false) == OPEN_HEXEDIT && open_with(".z5", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(!strcmp(open_prog(OPEN_FROTZ), "/sys/wm/frotz"));
    CHECK(open_with("pong.ch8", bin, 4, false, false) == OPEN_CHIP8 && open_with("A.SC8", bin, 4, false, false) == OPEN_CHIP8);
    CHECK(open_with("g.xo8", txt, 5, false, false) == OPEN_CHIP8 && open_with("g.Ch8", bin, 4, false, false) == OPEN_CHIP8);
    CHECK(!strcmp(open_prog(OPEN_CHIP8), "/sys/wm/chip8"));
    CHECK(open_with("x.lua", bin, 4, false, false) == OPEN_NOTEPAD);   // extension beats content
    CHECK(open_with("main.c", txt, 5, false, false) == OPEN_NOTEPAD && open_with("a.h", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("a.conf", txt, 5, false, false) == OPEN_NOTEPAD && open_with("a.ini", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("a.menu", txt, 5, false, false) == OPEN_NOTEPAD && open_with("a.sh", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with(".shrc", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("prog", elf, 6, true, false) == OPEN_TERM);
    CHECK(open_with("prog", elf, 6, true, true) == OPEN_SELF);   // a window program
    CHECK(open_with("a.txt", txt, 5, false, true) == OPEN_NOTEPAD);   // gui only counts with the execute bit
    CHECK(open_prog(OPEN_SELF) == NULL);   // the execute bit decides
    CHECK(open_with("prog.txt", elf, 6, true, false) == OPEN_TERM);
    CHECK(open_with("prog", elf, 6, false, false) == OPEN_HEXEDIT);   // an ELF without it is data
    CHECK(open_with("x.lua", txt, 5, true, false) == OPEN_TERM);   // an executable "#!" script
    CHECK(open_with("x.lua", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("data.bin", bin, 4, false, false) == OPEN_HEXEDIT);
    CHECK(open_with("a.fvb", bin, 4, false, false) == OPEN_IMGVIEW && open_with("A.FVB", txt, 5, false, false) == OPEN_IMGVIEW);
    CHECK(open_with("cat.fvb.gz", bin, 4, false, false) == OPEN_IMGVIEW && open_with("x.gz", bin, 4, false, false) == OPEN_HEXEDIT);
    CHECK(open_with("a.png", bin, 4, false, false) == OPEN_IMGVIEW && open_with("a.JPG", bin, 4, false, false) == OPEN_IMGVIEW);
    CHECK(open_with("a.jpeg", bin, 4, false, false) == OPEN_IMGVIEW && open_with("a.Gif", bin, 4, false, false) == OPEN_IMGVIEW);
    CHECK(open_with("a.bmp", bin, 4, false, false) == OPEN_IMGVIEW && open_with("a.png.txt", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(strcmp(open_prog(OPEN_IMGVIEW), "/sys/wm/imgview") == 0);
    CHECK(open_with("empty", NULL, 0, false, false) == OPEN_NOTEPAD);
    CHECK(open_with("notes", txt, 5, false, false) == OPEN_NOTEPAD);
    CHECK(!strcmp(open_prog(OPEN_NOTEPAD), "/sys/wm/notepad"));
    CHECK(!strcmp(open_prog(OPEN_TERM), "/sys/wm/term"));
    CHECK(!strcmp(open_prog(OPEN_HEXEDIT), "/sys/wm/hexedit"));
}


// ---- open_is_gui -----------------------------------------------------------------------------------

static void put16(unsigned char *p, unsigned v) { p[0] = v & 255; p[1] = v >> 8; }
static void put32(unsigned char *p, unsigned v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }

// Write a little ELF32 file at root/name: a header, a .shstrtab and a section named `sec` (NULL: none).
// bad: 0 good, 1 truncated before the section headers, 2 shstrndx out of range, 3 name offset past the
// string table, 4 64-bit class.
static void make_elf(const char *name, const char *sec, int bad)
{
    unsigned char f[256] = { 0 };
    char tab[64];
    size_t t = 0;
    tab[t++] = 0;
    int off_shstr = (int)t; strcpy(tab + t, ".shstrtab"); t += 10;
    int off_sec = (int)t;
    if (sec) { strcpy(tab + t, sec); t += strlen(sec) + 1; }
    memcpy(f, "\x7f" "ELF", 4);
    f[4] = bad == 4 ? 2 : 1;
    f[5] = 1;
    unsigned tab_off = 64, sh_off = 128, nsec = 3;
    memcpy(f + tab_off, tab, t);
    put32(f + 32, sh_off);
    put16(f + 46, 40);
    put16(f + 48, nsec);
    put16(f + 50, bad == 2 ? 9 : 1);
    unsigned char *s1 = f + sh_off + 40, *s2 = f + sh_off + 80;
    put32(s1, off_shstr); put32(s1 + 16, tab_off); put32(s1 + 20, (unsigned)t);
    put32(s2, bad == 3 ? 500 : (unsigned)off_sec); put32(s2 + 16, tab_off); put32(s2 + 20, 1);
    size_t len = bad == 1 ? 100 : sh_off + 3 * 40;
    FILE *fp = fopen(P(name), "wb");
    fwrite(f, 1, len, fp);
    fclose(fp);
}

static void write_text(const char *name, const char *text)
{
    FILE *fp = fopen(P(name), "wb");
    fputs(text, fp);
    fclose(fp);
}

static bool gui_file(const char *name)
{
    unsigned char head[512];
    FILE *fp = fopen(P(name), "rb");
    size_t n = fp ? fread(head, 1, sizeof head, fp) : 0;
    if (fp)
        fclose(fp);
    return open_is_gui(P(name), head, n);
}

static bool gui_text(const char *text, size_t n)   // a script whose first n bytes are `text`
{
    return open_is_gui("/nonexistent", (const unsigned char *)text, n);
}

static void test_gui(void)
{
    make_elf("g.elf", ".ace.gui", 0);
    make_elf("plain.elf", ".other", 0);
    make_elf("none.elf", NULL, 0);
    make_elf("short.elf", ".ace.gu", 0);
    make_elf("long.elf", ".ace.guix", 0);
    make_elf("trunc.elf", ".ace.gui", 1);
    make_elf("idx.elf", ".ace.gui", 2);
    make_elf("name.elf", ".ace.gui", 3);
    make_elf("big.elf", ".ace.gui", 4);
    CHECK(gui_file("g.elf"));
    CHECK(!gui_file("plain.elf") && !gui_file("none.elf"));
    CHECK(!gui_file("short.elf") && !gui_file("long.elf"));
    CHECK(!gui_file("trunc.elf") && !gui_file("idx.elf") && !gui_file("name.elf") && !gui_file("big.elf"));
    write_text("data.bin", "\x01\x02\x03\x04 binary \x05 data");
    CHECK(!gui_file("data.bin"));

    char line[300];
    snprintf(line, sizeof line, "#!%s\n", P("g.elf"));
    write_text("s1", line);
    CHECK(gui_file("s1"));
    snprintf(line, sizeof line, "#!%s -x\n", P("plain.elf"));
    write_text("s2", line);
    CHECK(!gui_file("s2"));
    write_text("s3", "#!/no/such/interp\n");
    CHECK(!gui_file("s3"));
    snprintf(line, sizeof line, "#!%s\n", P("s4m"));   // an interpreter that is a script with the marker
    write_text("s4m", "# ace: gui\n");
    write_text("s4", line);
    CHECK(!gui_file("s4"));

    const char lua[] = "#!/sys/sh/lua\n\n-- ace: gui\nprint(1)\n";
    CHECK(gui_text(lua, sizeof lua - 1));
    const char sp[] = "#!/sys/sh/lua\n  -- ace: gui  \n";
    CHECK(gui_text(sp, sizeof sp - 1));
    const char more[] = "#!/sys/sh/lua\n-- ace: gui, please\n";
    CHECK(!gui_text(more, sizeof more - 1));
    const char sh[] = "#!/bin/sh\n# ace: gui\n";
    CHECK(gui_text(sh, sizeof sh - 1));
    const char crlf[] = "#!/sys/sh/lua\r\n-- ace: gui\r\nx\r\n";
    CHECK(gui_text(crlf, sizeof crlf - 1));
    char late[600];
    memset(late, '\n', sizeof late);
    memcpy(late + 512, "-- ace: gui\n", 12);
    CHECK(!gui_text(late, 512));
    CHECK(!gui_text("", 0));
    CHECK(!gui_text("#!", 2));
}


static void test_open_file(void)
{
    const char *prog = (const char *)1;
    CHECK(open_file(P("no/such/file"), &prog) == ENOENT && prog == NULL);
    CHECK(open_file(P("no/such/file"), NULL) == ENOENT);
}

int main(void)
{
    snprintf(root, sizeof root, "/tmp/test_open_util_XXXXXX");
    if (!mkdtemp(root)) { perror("mkdtemp"); return 2; }
    test_open();
    test_gui();
    test_open_file();
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    if (system(cmd) != 0)
        perror("rm");
    printf("test_open_util: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
