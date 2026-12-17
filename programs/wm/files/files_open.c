// files_open.c: see files_open.h.
#include "files_open.h"

#include <stdbool.h>

#include <string.h>
#include <strings.h>

static const char *const TEXT_EXT[] = {
    "txt", "c", "h", "lua", "conf", "ini", "menu", "sh", "shrc",
};

static bool has_ext(const char *name, const char *ext)
{
    const char *dot = strrchr(name, '.');
    return dot && strcasecmp(dot + 1, ext) == 0;
}

// ".fvb.gz": the image format, gzipped (pixed reads and writes it).
static bool has_fvb_gz_ext(const char *name)
{
    size_t len = strlen(name);
    return len >= 7 && strcasecmp(name + len - 7, ".fvb.gz") == 0;
}

static bool has_text_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot)
        return false;
    for (size_t i = 0; i < sizeof TEXT_EXT / sizeof *TEXT_EXT; i++)
        if (strcasecmp(dot + 1, TEXT_EXT[i]) == 0)
            return true;
    return false;
}

fo_opener fo_open_with(const char *name, const unsigned char *head, size_t n, bool exec, bool gui)
{
    if (exec)
        return gui ? FO_SELF : FO_TERM;   // an executable ELF or #! script: a window program alone, else in a terminal
    if (has_ext(name, "fvb") || has_fvb_gz_ext(name))
        return FO_PIXED;
    if (has_ext(name, "md"))
        return FO_MDVIEW;
    if (has_ext(name, "wav") || has_ext(name, "mp3") || has_ext(name, "mod") || has_ext(name, "xm"))
        return FO_PLAYER;
    if (has_text_ext(name))
        return FO_NOTEPAD;
    if (n > 0 && memchr(head, '\0', n))
        return FO_HEXEDIT;
    return FO_NOTEPAD;
}

const char *fo_opener_path(fo_opener o)
{
    switch (o) {
    case FO_SELF:
        return NULL;
    case FO_TERM:
        return "/sys/wm/term";
    case FO_HEXEDIT:
        return "/sys/wm/hexedit";
    case FO_PIXED:
        return "/sys/wm/pixed";
    case FO_MDVIEW:
        return "/sys/wm/mdview";
    case FO_PLAYER:
        return "/sys/wm/player";
    default:
        return "/sys/wm/notepad";
    }
}
