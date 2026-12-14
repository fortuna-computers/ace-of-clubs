// files_open.c: see files_open.h.
#include "files_open.h"

#include <stdbool.h>

#include <string.h>
#include <strings.h>

static const char *const TEXT_EXT[] = {
    "txt", "md", "c", "h", "lua", "conf", "ini", "menu", "sh", "shrc",
};

static bool has_ext(const char *name, const char *ext)
{
    const char *dot = strrchr(name, '.');
    return dot && strcasecmp(dot + 1, ext) == 0;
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

fo_opener fo_open_with(const char *name, const unsigned char *head, size_t n)
{
    if (n >= 4 && memcmp(head, "\x7f" "ELF", 4) == 0)
        return FO_TERM;
    if (has_ext(name, "fvb"))
        return FO_PIXED;
    if (has_text_ext(name))
        return FO_NOTEPAD;
    if (n > 0 && memchr(head, '\0', n))
        return FO_HEXEDIT;
    return FO_NOTEPAD;
}

const char *fo_opener_path(fo_opener o)
{
    switch (o) {
    case FO_TERM:
        return "/sys/term";
    case FO_HEXEDIT:
        return "/sys/hexedit";
    case FO_PIXED:
        return "/sys/pixed";
    default:
        return "/sys/notepad";
    }
}
