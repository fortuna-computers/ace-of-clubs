// Host unit tests for the ROM disk's file table (fs_rom_dir.c).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs_rom_dir.h"

static const uint8_t hello[] = "Hello!";   // 7 bytes, NUL included
static const uint8_t empty[1];

static const fs_rom_file_t files[] = {
    { "README", hello, 3, 3, false, false },
    { "empty", empty, 0, 0, false, false },
    { "hello.txt", hello, sizeof hello, sizeof hello, false, false },
    { "test/a", hello, 3, 3, false, false },
    { "test/b", empty, 0, 0, false, false },
};
#define COUNT (sizeof files / sizeof files[0])

static void test_root_paths(void)
{
    assert(fs_rom_is_root(""));
    assert(fs_rom_is_root("/"));
    assert(!fs_rom_is_root("/hello.txt"));
    assert(!fs_rom_is_root("//"));
}

static void test_find_by_name(void)
{
    assert(fs_rom_find(files, COUNT, "/hello.txt") == &files[2]);
    assert(fs_rom_find(files, COUNT, "/README") == &files[0]);
}

static void test_find_misses(void)
{
    assert(fs_rom_find(files, COUNT, "/nope") == NULL);
    assert(fs_rom_find(files, COUNT, "/readme") == NULL);       // names are case-sensitive
    assert(fs_rom_find(files, COUNT, "hello.txt") == NULL);     // the VFS always passes a leading /
    assert(fs_rom_find(files, COUNT, "/hello.txt/") == NULL);   // a file is not a directory
    assert(fs_rom_find(files, COUNT, "/x/hello.txt") == NULL);
    assert(fs_rom_find(files, COUNT, "/test") == NULL);         // a directory is not a file
    assert(fs_rom_find(files, COUNT, "/") == NULL);
    assert(fs_rom_find(files, 0, "/hello.txt") == NULL);        // empty disk
}

static void test_read_whole_and_partial(void)
{
    char buf[16];
    memset(buf, 'x', sizeof buf);
    assert(fs_rom_read(&files[2], 0, buf, sizeof buf) == sizeof hello);
    assert(strcmp(buf, "Hello!") == 0);
    assert(fs_rom_read(&files[2], 2, buf, 3) == 3);
    assert(memcmp(buf, "llo", 3) == 0);
}

static void test_read_stops_at_the_end(void)
{
    char buf[16];
    assert(fs_rom_read(&files[2], 5, buf, sizeof buf) == 2);
    assert(fs_rom_read(&files[2], sizeof hello, buf, sizeof buf) == 0);
    assert(fs_rom_read(&files[2], 1000, buf, sizeof buf) == 0);
    assert(fs_rom_read(&files[1], 0, buf, sizeof buf) == 0);    // empty file
    assert(fs_rom_read(&files[2], 0, buf, 0) == 0);
}

static void test_total_size(void)
{
    assert(fs_rom_total_size(files, COUNT) == 3 + 0 + sizeof hello + 3 + 0);
    assert(fs_rom_total_size(files, 0) == 0);
}

static void test_find_in_directory(void)
{
    assert(fs_rom_find(files, COUNT, "/test/a") == &files[3]);
    assert(fs_rom_find(files, COUNT, "/test/c") == NULL);
}

static void test_is_dir(void)
{
    assert(fs_rom_is_dir(files, COUNT, "/test"));
    assert(!fs_rom_is_dir(files, COUNT, "/tes"));        // a prefix of a name is not a directory
    assert(!fs_rom_is_dir(files, COUNT, "/hello.txt"));
    assert(!fs_rom_is_dir(files, COUNT, "/"));           // the root has its own test
    assert(!fs_rom_is_dir(files, COUNT, ""));
    assert(!fs_rom_is_dir(files, 0, "/test"));
}

static void list(const char *dir, const char *expected)
{
    char out[128] = "";
    char name[FS_ROM_NAME_MAX + 1];
    const fs_rom_file_t *f;
    size_t cursor = 0;
    while (fs_rom_dir_next(files, COUNT, dir, &cursor, name, &f)) {
        strcat(out, name);
        strcat(out, f ? " " : "/ ");
    }
    assert(strcmp(out, expected) == 0);
}

static void test_listing(void)
{
    list("", "README empty hello.txt test/ ");   // the subdirectory once, not per file
    list("/", "README empty hello.txt test/ ");
    list("/test", "a b ");
    list("/nope", "");
    list("/hello.txt", "");
}

// Two levels, as /sys/lualib/socket/ (LuaSocket's layout, task 8.13).
static const fs_rom_file_t deep[] = {
    { "lualib/ace.so", hello, 3, 3, false, false },
    { "lualib/socket.lua", hello, 3, 3, false, false },
    { "lualib/socket/core.so", hello, 3, 3, false, false },
    { "lualib/socket/http.lua", hello, 3, 3, false, false },
    { "lualib/mime/core.so", hello, 3, 3, false, false },
    { "lualib/mime.lua", hello, 3, 3, false, false },
};
#define DEEP_COUNT (sizeof deep / sizeof deep[0])

static void list_deep(const char *dir, const char *expected)
{
    char out[128] = "";
    char name[FS_ROM_NAME_MAX + 1];
    const fs_rom_file_t *f;
    size_t cursor = 0;
    while (fs_rom_dir_next(deep, DEEP_COUNT, dir, &cursor, name, &f)) {
        strcat(out, name);
        strcat(out, f ? " " : "/ ");
    }
    assert(strcmp(out, expected) == 0);
}

static void test_two_levels(void)
{
    list_deep("", "lualib/ ");
    list_deep("/lualib", "ace.so socket.lua socket/ mime/ mime.lua ");   // each subdirectory once
    list_deep("/lualib/socket", "core.so http.lua ");
    list_deep("/lualib/mime", "core.so ");
    list_deep("/lualib/soc", "");                        // a prefix is not a directory
    list_deep("/lualib/socket.lua", "");
    assert(fs_rom_is_dir(deep, DEEP_COUNT, "/lualib/socket"));
    assert(!fs_rom_is_dir(deep, DEEP_COUNT, "/lualib/socket.lua"));
    assert(fs_rom_find(deep, DEEP_COUNT, "/lualib/socket/core.so") == &deep[2]);
    assert(fs_rom_find(deep, DEEP_COUNT, "/lualib/socket") == NULL);
}

// --- Flash image reader ------------------------------------------------------

#define API 7
#define IMG_MAX 512

static void put32(uint8_t *img, size_t off, uint32_t v) { memcpy(img + off, &v, 4); }

// Build an image of n files in img (names must be given in the order wanted);
// returns its size. Data: each file's bytes are its name, 4-byte aligned.
static size_t make_image(uint8_t *img, const char *const *names, const uint32_t *sizes, uint32_t n)
{
    memset(img, 0, IMG_MAX);
    memcpy(img, "AROM", 4);
    put32(img, 4, 2);
    put32(img, 8, API);
    put32(img, 12, n);
    strcpy((char *)img + 20, "2026-12-14 15:42");
    size_t pos = 48 + n * 20, str = pos;
    for (uint32_t i = 0; i < n; i++) {
        put32(img, 48 + i * 20, (uint32_t)pos);
        strcpy((char *)img + pos, names[i]);
        pos += strlen(names[i]) + 1;
    }
    (void)str;
    for (uint32_t i = 0; i < n; i++) {
        pos = (pos + 3) & ~(size_t)3;
        put32(img, 48 + i * 20 + 4, (uint32_t)pos);
        put32(img, 48 + i * 20 + 8, sizes[i]);
        put32(img, 48 + i * 20 + 12, sizes[i]);   // stored; flags stay 0
        memset(img + pos, 'a' + (int)i, sizes[i]);
        pos += sizes[i];
    }
    put32(img, 16, (uint32_t)pos);
    return pos;
}

static const char *const N3[] = { "empty", "hello", "tests/x" };
static const uint32_t S3[] = { 0, 5, 9 };

static bool parse(uint8_t *img, size_t len, char *err)
{
    fs_rom_header_t h;
    fs_rom_file_t f[8];
    return fs_rom_image_header(img, len, API, &h, err, 100) &&
           fs_rom_image_files(img, len, &h, f, err, 100);
}

static void test_image_good(void)
{
    uint8_t img[IMG_MAX];
    char err[100];
    size_t len = make_image(img, N3, S3, 3);
    fs_rom_header_t h;
    fs_rom_file_t f[3];
    assert(fs_rom_image_header(img, len, API, &h, err, sizeof err));
    assert(h.api == API && h.count == 3 && h.image_size == len);
    assert(strcmp(h.built, "2026-12-14 15:42") == 0);
    assert(fs_rom_image_files(img, len, &h, f, err, sizeof err));
    const fs_rom_file_t *e = fs_rom_find(f, 3, "/empty");
    assert(e && e->size == 0);
    const fs_rom_file_t *x = fs_rom_find(f, 3, "/tests/x");
    assert(x && x->size == 9 && ((uintptr_t)x->data & 3) == 0);
    char buf[10];
    assert(fs_rom_read(x, 0, buf, sizeof buf) == 9 && memcmp(buf, "ccccccccc", 9) == 0);
    assert(fs_rom_is_dir(f, 3, "/tests"));
    // Trailing bytes after image_size are fine (the partition is bigger).
    assert(parse(img, IMG_MAX, err));
}

static void test_image_empty(void)
{
    uint8_t img[IMG_MAX];
    char err[100];
    size_t len = make_image(img, N3, S3, 0);
    assert(len == 48 && parse(img, len, err));
}

static void test_image_header_refusals(void)
{
    uint8_t img[IMG_MAX];
    char err[100];
    fs_rom_header_t h;
    size_t len = make_image(img, N3, S3, 3);
    assert(!fs_rom_image_header(img, 47, API, &h, err, sizeof err));
    uint8_t bad[IMG_MAX];
    memcpy(bad, img, sizeof bad);
    memset(bad, 0xFF, 4);
    assert(!parse(bad, len, err) && strcmp(err, "no ROM image (blank partition)") == 0);
    memcpy(bad, img, sizeof bad);
    bad[0] = 'X';
    assert(!parse(bad, len, err) && strcmp(err, "not a ROM image") == 0);
    memcpy(bad, img, sizeof bad);
    put32(bad, 4, 1);
    assert(!parse(bad, len, err) && strcmp(err, "image format 1, kernel reads 2") == 0);
    memcpy(bad, img, sizeof bad);
    put32(bad, 8, API + 1);
    assert(!parse(bad, len, err) && strcmp(err, "image built for API 8, kernel has API 7") == 0);
    memcpy(bad, img, sizeof bad);
    assert(!parse(bad, len - 1, err));                  // image_size > len
    put32(bad, 16, 60);                                 // smaller than the table
    assert(!parse(bad, len, err));
}

static void test_image_table_refusals(void)
{
    uint8_t img[IMG_MAX], bad[IMG_MAX];
    char err[100];
    size_t len = make_image(img, N3, S3, 3);

    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 20, 4000);                          // entry 1 name_off out of range
    assert(!parse(bad, len, err) && strcmp(err, "entry 1: name outside the image") == 0);

    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 20, 10);                            // inside the table
    assert(!parse(bad, len, err) && strstr(err, "entry 1: name") == err);

    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 40 + 4, (uint32_t)len - 3);         // entry 2: data past the end
    assert(!parse(bad, len, err) && strcmp(err, "entry 2: data past the end") == 0);

    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 40 + 4, 0xFFFFFFFCu);               // data_off + size overflows 32 bits
    assert(!parse(bad, len, err) && strcmp(err, "entry 2: data past the end") == 0);

    // Name without NUL: the last name runs to the image's end.
    memcpy(bad, img, sizeof bad);
    size_t last = 48 + 60;                              // strings start; "tests/x" is the last
    size_t nul = last + strlen("empty") + 1 + strlen("hello") + 1 + strlen("tests/x");
    bad[nul] = 'z';
    put32(bad, 16, (uint32_t)nul + 1);
    for (int i = 0; i < 3; i++) {                       // every file empty, at the end
        put32(bad, 48 + i * 20 + 4, (uint32_t)nul + 1);
        put32(bad, 48 + i * 20 + 8, 0);
        put32(bad, 48 + i * 20 + 12, 0);
    }
    assert(!parse(bad, nul + 1, err) && strcmp(err, "entry 2: name not terminated") == 0);

    // Empty name: point entry 0 at the NUL ending "empty".
    memcpy(bad, img, sizeof bad);
    put32(bad, 48, (uint32_t)(last + strlen("empty")));
    assert(!parse(bad, len, err) && strcmp(err, "entry 0: empty name") == 0);

    // Format 2 fields: flags and stored size.
    len = make_image(img, N3, S3, 3);
    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 20 + 16, 4);                        // entry 1: bit 2 is not a flag
    assert(!parse(bad, len, err) && strcmp(err, "entry 1: unknown flags 0x4") == 0);
    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 20 + 12, 4);                        // plain, stored 4 != size 5
    assert(!parse(bad, len, err) && strcmp(err, "entry 1: stored size differs") == 0);
    memcpy(bad, img, sizeof bad);
    put32(bad, 48 + 20 + 16, 1);                        // compressed: stored may differ...
    assert(parse(bad, len, err));
    put32(bad, 48 + 20 + 12, (uint32_t)len);            // ...but not run past the end
    assert(!parse(bad, len, err) && strcmp(err, "entry 1: data past the end") == 0);

    const char *const unordered[] = { "b", "a" };
    const uint32_t sz[] = { 1, 1 };
    len = make_image(img, unordered, sz, 2);
    assert(!parse(img, len, err) && strcmp(err, "entry 1: names out of order") == 0);
    const char *const dup[] = { "a", "a" };
    len = make_image(img, dup, sz, 2);
    assert(!parse(img, len, err) && strcmp(err, "entry 1: names out of order") == 0);
}

// A file is executable when its bytes start with "\x7fELF" or "#!".
static void test_image_exec_flag(void)
{
    const char *const names[] = { "a.elf", "b.sh", "c.txt", "d.elf3", "e.empty", "f.bang1" };
    const char *const data[] = { "\x7f" "ELF\1", "#!/sys/sh/sh\n", "hello\n", "\x7f" "EL", "", "#" };
    uint32_t sizes[6];
    for (int i = 0; i < 6; i++)
        sizes[i] = (uint32_t)strlen(data[i]);
    uint8_t img[IMG_MAX];
    char err[100];
    size_t len = make_image(img, names, sizes, 6);
    for (int i = 0; i < 6; i++) {
        // mkrom.py sets the flag; the reader only passes it on.
        if (data[i][0] == '\x7f' && strlen(data[i]) >= 4) put32(img, 48 + i * 20 + 16, 2);
        if (data[i][0] == '#' && strlen(data[i]) >= 2) put32(img, 48 + i * 20 + 16, 2);
        uint32_t off;
        memcpy(&off, img + 48 + i * 20 + 4, 4);
        memcpy(img + off, data[i], sizes[i]);
    }
    fs_rom_header_t h;
    fs_rom_file_t f[6];
    assert(fs_rom_image_header(img, len, API, &h, err, sizeof err));
    assert(fs_rom_image_files(img, len, &h, f, err, sizeof err));
    assert(f[0].exec && f[1].exec);
    assert(!f[2].exec && !f[3].exec && !f[4].exec && !f[5].exec);
}

// The image mkrom.py wrote from fs/test/rom_fixture/manifest.txt.
static void test_image_from_mkrom(const char *path)
{
    FILE *f = fopen(path, "rb");
    assert(f);
    static uint8_t img[4096];
    size_t len = fread(img, 1, sizeof img, f);
    fclose(f);
    char err[100];
    fs_rom_header_t h;
    fs_rom_file_t files[4];
    assert(fs_rom_image_header(img, len, 5, &h, err, sizeof err));
    assert(h.count == 4 && h.image_size == len && strcmp(h.built, "2026-01-02 03:04") == 0);
    assert(fs_rom_image_files(img, len, &h, files, err, sizeof err));
    assert(strcmp(files[0].name, "empty") == 0 && files[0].size == 0);
    assert(strcmp(files[1].name, "hello.txt") == 0 && files[1].size == 6);
    assert(!files[1].compressed && files[1].stored == 6);   // marked z, too small to pay
    assert(memcmp(files[1].data, "hello\n", 6) == 0);
    assert(strcmp(files[2].name, "tests/sub") == 0 && files[2].size == 12);
    assert(memcmp(files[2].data, "in a folder\n", 12) == 0);
    assert(strcmp(files[3].name, "zipped.txt") == 0 && files[3].size == 3600);
    assert(files[3].compressed && files[3].stored < files[3].size / 2);
    assert(files[3].data[0] == 0x78);                       // a zlib header
    assert(!files[0].compressed && !files[2].compressed && !files[3].exec);
    assert(((uintptr_t)files[1].data & 3) == 0 && (files[2].data - img) % 4 == 0);
    assert(!fs_rom_image_header(img, len, 6, &h, err, sizeof err));
}

int main(int argc, char **argv)
{
    test_image_good();
    test_image_empty();
    test_image_header_refusals();
    test_image_table_refusals();
    test_image_exec_flag();
    if (argc > 1)
        test_image_from_mkrom(argv[1]);
    test_two_levels();
    test_find_in_directory();
    test_is_dir();
    test_listing();
    test_root_paths();
    test_find_by_name();
    test_find_misses();
    test_read_whole_and_partial();
    test_read_stops_at_the_end();
    test_total_size();
    printf("fs rom tests passed\n");
    return 0;
}
