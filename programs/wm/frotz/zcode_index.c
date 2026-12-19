#include "zcode_index.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

int zi_parse(const char *text, zi_entry *out, int max, zi_bad_cb bad, void *user)
{
    int n = 0, line = 0;
    while (*text) {
        const char *end = strchr(text, '\n');
        size_t len = end ? (size_t)(end - text) : strlen(text);
        const char *next = end ? end + 1 : text + len;
        line++;
        while (len > 0 && (text[len - 1] == '\r' || isspace((unsigned char)text[len - 1])))
            len--;
        while (len > 0 && isspace((unsigned char)*text)) {
            text++;
            len--;
        }
        if (len == 0 || *text == '#') {
            text = next;
            continue;
        }
        size_t flen = 0;
        while (flen < len && !isspace((unsigned char)text[flen]))
            flen++;
        const char *title = text + flen;
        size_t tlen = len - flen;
        while (tlen > 0 && isspace((unsigned char)*title)) {
            title++;
            tlen--;
        }
        const char *why = NULL;
        if (tlen == 0)
            why = "no title after the file name";
        else if (flen >= ZI_FILE_MAX)
            why = "file name too long";
        else if (tlen >= ZI_TITLE_MAX)
            why = "title too long";
        else if (n >= max)
            why = "too many stories";
        if (why) {
            if (bad)
                bad(line, why, user);
        } else {
            memcpy(out[n].file, text, flen);
            out[n].file[flen] = '\0';
            memcpy(out[n].title, title, tlen);
            out[n].title[tlen] = '\0';
            n++;
        }
        text = next;
    }
    return n;
}

const char *zi_title(const zi_entry *e, int n, const char *file)
{
    for (int i = 0; i < n; i++)
        if (strcmp(e[i].file, file) == 0)
            return e[i].title;
    return NULL;
}

int zi_is_story(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (dot == NULL || dot == name)
        return 0;
    dot++;
    if (dot[0] == 'z' || dot[0] == 'Z') {
        if (dot[1] >= '1' && dot[1] <= '8' && dot[2] == '\0')
            return 1;
        return strcasecmp(dot, "zblorb") == 0 || strcasecmp(dot, "zlb") == 0;
    }
    return 0;
}
