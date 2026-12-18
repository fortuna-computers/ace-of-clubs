// gopherwin: the 12x12 icons of the menu item types (17.1h2).
#include "gopher_icons.h"

#include <string.h>

#define ICON_W 12
#define ICON_H 12
#define HDR 9
#define FVB_SIZE (HDR + ICON_H * (ICON_W / 2))

// The art is data: one character per pixel. '.' is transparent; the other
// characters are the palette indices of KEY. Outlines are black so they show on
// the view's light field color.
static const struct {
    char ch;
    unsigned char index;
} KEY[] = {
    { 'k', 0 },  { 'b', 1 },  { 'G', 2 },  { 'g', 6 },
    { 'c', 7 },  { 'r', 8 },  { 'y', 14 }, { 'w', 15 },
};

// No icon uses this index: it is the FVB's transparent color.
#define TRANSPARENT_INDEX 5

typedef struct {
    const char *name;
    const char *rows[ICON_H];
} icon_t;

static const icon_t ICONS[] = {
    { "dir", {
        "............",
        "............",
        ".kkkk.......",
        ".kyyyk......",
        ".kyyyykkkkk.",
        ".kyyyyyyyyyk",
        ".kyyyyyyyyyk",
        ".kyyyyyyyyyk",
        ".kyyyyyyyyyk",
        ".kkkkkkkkkkk",
        "............",
        "............" } },
    { "txt", {
        "..kkkkkkkk..",
        "..kwwwwwwk..",
        "..kwkkkkwk..",
        "..kwwwwwwk..",
        "..kwkkkkwk..",
        "..kwwwwwwk..",
        "..kwkkkkwk..",
        "..kwwwwwwk..",
        "..kwkkkkwk..",
        "..kwwwwwwk..",
        "..kkkkkkkk..",
        "............" } },
    { "search", {
        "............",
        "...kkkk.....",
        "..kwwwwk....",
        ".kwwwwwwk...",
        ".kwwwwwwk...",
        ".kwwwwwwk...",
        ".kwwwwwwk...",
        "..kwwwwk....",
        "...kkkkk....",
        "........kk..",
        ".........kk.",
        "..........kk" } },
    { "www", {
        "............",
        "....kkkk....",
        "..kkbbggkk..",
        ".kbbbggbbbk.",
        ".kbbggggbbk.",
        ".kbggbbbbgk.",
        ".kbbbbbggbk.",
        ".kbbbggbbbk.",
        ".kbbggbbbbk.",
        "..kkbbbbkk..",
        "....kkkk....",
        "............" } },
    { "err", {
        "............",
        "....kkkk....",
        "..kkrrrrkk..",
        ".krrrrrrrrk.",
        ".krwrrrrwrk.",
        ".krrwrrwrrk.",
        ".krrrwwrrrk.",
        ".krrrwwrrrk.",
        ".krrwrrwrrk.",
        ".krwrrrrwrk.",
        "..kkrrrrkk..",
        "....kkkk...." } },
    { "bin", {
        "............",
        "..kkkkkkkk..",
        "..kwwwwwwk..",
        "..kwkkwwkk..",
        "..kwkkwkkk..",
        "..kwwwwwwk..",
        "..kwwkkwkk..",
        "..kwkkkwkk..",
        "..kwwwwwwk..",
        "..kwwwwwwk..",
        "..kkkkkkkk..",
        "............" } },
    { "img", {
        "kkkkkkkkkkkk",
        "kcccccccccck",
        "kcccccccyyck",
        "kcccccccyyck",
        "kcccccccccck",
        "kcccgggcccck",
        "kccggggggcck",
        "kcggggggggck",
        "kggggggggggk",
        "kggggggggggk",
        "kggggggggggk",
        "kkkkkkkkkkkk" } },
    { "snd", {
        "............",
        "......kkkk..",
        "......kk.kk.",
        "......kk....",
        "......kk....",
        "......kk....",
        "..kkk.kk....",
        ".kkkkkkk....",
        ".kkkkkk.....",
        "..kkkk......",
        "............",
        "............" } },
    { "tel", {
        "............",
        ".kkkkkkkkkk.",
        ".kkkkkkkkkk.",
        ".kgkkkkkkkk.",
        ".kkgkkkkkkk.",
        ".kgkkgggkkk.",
        ".kkkkkkkkkk.",
        ".kkkkkkkkkk.",
        ".kkkkkkkkkk.",
        "....kkkk....",
        "..kkkkkkkk..",
        "............" } },
    { "cso", {
        "............",
        ".kkkkkkkkkk.",
        ".kwwwwwwwwk.",
        ".kwwkkwwwwk.",
        ".kwkkkkwkkk.",
        ".kwwkkwwwwk.",
        ".kwwwwwwkkk.",
        ".kwwkkkkwwk.",
        ".kwkkkkkkwk.",
        ".kwwwwwwwwk.",
        ".kkkkkkkkkk.",
        "............" } },
    { "unknown", {
        "............",
        "..kkkkkkkk..",
        "..kwwwwwwk..",
        "..kwkkkkwk..",
        "..kwwwwkwk..",
        "..kwwkkkwk..",
        "..kwwkwwwk..",
        "..kwwwwwwk..",
        "..kwwkwwwk..",
        "..kwwwwwwk..",
        "..kkkkkkkk..",
        "............" } },
};

#define NICONS (sizeof ICONS / sizeof *ICONS)

const char *gicon_name(char type)
{
    switch (type) {
    case '1': return "dir";
    case '0': return "txt";
    case '7': return "search";
    case 'h': return "www";
    case '3': return "err";
    case '9': case '5': case 'd': return "bin";
    case 'g': case 'I': case 'p': return "img";
    case 's': return "snd";
    case '8': case 'T': return "tel";
    case '2': return "cso";
    default: return "unknown";
    }
}

static int key_index(char ch)
{
    if (ch == '.')
        return TRANSPARENT_INDEX;
    for (size_t i = 0; i < sizeof KEY / sizeof *KEY; i++)
        if (KEY[i].ch == ch)
            return KEY[i].index;
    return -1;
}

// 0 when the art has a wrong row or character: the icon is then not offered.
static int build(const icon_t *ic, unsigned char *out)
{
    out[0] = 'F';
    out[1] = 'B';
    out[2] = 1;
    out[3] = ICON_W;
    out[4] = 0;
    out[5] = ICON_H;
    out[6] = 0;
    out[7] = TRANSPARENT_INDEX;
    out[8] = 0;   // uncompressed
    unsigned char *p = out + HDR;
    for (int y = 0; y < ICON_H; y++) {
        const char *row = ic->rows[y];
        if (row == NULL || strlen(row) != ICON_W)
            return 0;
        for (int x = 0; x < ICON_W; x += 2) {
            int a = key_index(row[x]), b = key_index(row[x + 1]);
            if (a < 0 || b < 0)
                return 0;
            *p++ = (unsigned char)(a << 4 | b);
        }
    }
    return 1;
}

const void *gicon_fvb(const char *name, size_t *n)
{
    static unsigned char fvb[NICONS][FVB_SIZE];
    static signed char state[NICONS];   // 0 not built, 1 built, -1 bad art
    for (size_t i = 0; i < NICONS; i++) {
        if (strcmp(ICONS[i].name, name) != 0)
            continue;
        if (state[i] == 0)
            state[i] = build(&ICONS[i], fvb[i]) ? 1 : -1;
        if (state[i] < 0)
            return NULL;
        if (n != NULL)
            *n = FVB_SIZE;
        return fvb[i];
    }
    return NULL;
}
