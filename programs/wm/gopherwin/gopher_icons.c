// gopherwin: the 12x12 icons of the menu item types (17.1h2). The pixels are in the art sheet
// (art/ui/sheet.png, group gopher; task 9.15); this file maps item types to them and builds the FVBs.
#include "gopher_icons.h"

#include <string.h>

#include "gopher_art_data.h"

#define ICON_W 12
#define ICON_H 12
#define FVB_SIZE (9 + ICON_H * (ICON_W / 2))

typedef struct {
    const char *name;
    const art_image *image;
} icon_t;

static const icon_t ICONS[] = {
    { "dir", &ART_GOPHER_DIR },       { "txt", &ART_GOPHER_TXT },
    { "search", &ART_GOPHER_SEARCH }, { "www", &ART_GOPHER_WWW },
    { "err", &ART_GOPHER_ERR },       { "bin", &ART_GOPHER_BIN },
    { "img", &ART_GOPHER_IMG },       { "snd", &ART_GOPHER_SND },
    { "tel", &ART_GOPHER_TEL },       { "cso", &ART_GOPHER_CSO },
    { "unknown", &ART_GOPHER_UNKNOWN },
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

const void *gicon_fvb(const char *name, size_t *n)
{
    static unsigned char fvb[NICONS][FVB_SIZE];
    static signed char state[NICONS];   // 0 not built, 1 built, -1 bad art
    for (size_t i = 0; i < NICONS; i++) {
        if (strcmp(ICONS[i].name, name) != 0)
            continue;
        if (state[i] == 0) {
            const art_image *img = ICONS[i].image;
            state[i] = img->w == ICON_W && img->h == ICON_H
                       && art_fvb(img, 0, fvb[i], sizeof fvb[i]) == FVB_SIZE ? 1 : -1;
        }
        if (state[i] < 0)
            return NULL;
        if (n != NULL)
            *n = FVB_SIZE;
        return fvb[i];
    }
    return NULL;
}
