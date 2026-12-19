// gemini: header parsing and MIME type.
#include "gemini_resp.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

int gemini_header_parse(const char *line, size_t len, int *status, char *meta, size_t meta_size)
{
    if (len < 2 || !isdigit((unsigned char)line[0]) || !isdigit((unsigned char)line[1]))
        return -1;
    int s = (line[0] - '0') * 10 + (line[1] - '0');
    if (s < 10 || s > 69)
        return -1;
    size_t ml = 0;
    if (len > 2) {
        if (line[2] != ' ')
            return -1;
        ml = len - 3;
    }
    if (ml > GEMINI_META_MAX || ml + 1 > meta_size)
        return -1;
    if (ml > 0)
        memcpy(meta, line + 3, ml);
    meta[ml] = '\0';
    *status = s;
    return 0;
}

const char *gemini_status_text(int status)
{
    switch (status) {
    case 10: return "Input";
    case 11: return "Sensitive input";
    case 20: return "Success";
    case 30: return "Temporary redirect";
    case 31: return "Permanent redirect";
    case 40: return "Temporary failure";
    case 41: return "Server unavailable";
    case 42: return "CGI error";
    case 43: return "Proxy error";
    case 44: return "Slow down";
    case 50: return "Permanent failure";
    case 51: return "Not found";
    case 52: return "Gone";
    case 53: return "Proxy request refused";
    case 59: return "Bad request";
    case 60: return "Client certificate required";
    case 61: return "Certificate not authorised";
    case 62: return "Certificate not valid";
    }
    switch (status / 10) {
    case 1: return "Input";
    case 2: return "Success";
    case 3: return "Redirect";
    case 4: return "Temporary failure";
    case 5: return "Permanent failure";
    case 6: return "Client certificate required";
    }
    return "Unknown status";
}

static void copy_lower(char *dst, size_t size, const char *s, size_t n)
{
    if (n + 1 > size)
        n = size - 1;
    for (size_t i = 0; i < n; i++)
        dst[i] = (char)tolower((unsigned char)s[i]);
    dst[n] = '\0';
}

void gemini_mime(const char *meta, char *type, size_t type_size, char *charset, size_t charset_size)
{
    while (*meta == ' ' || *meta == '\t')
        meta++;
    size_t tl = strcspn(meta, "; \t");
    if (tl == 0)
        strncpy(type, "text/gemini", type_size);
    else
        copy_lower(type, type_size, meta, tl);
    type[type_size - 1] = '\0';

    strncpy(charset, "utf-8", charset_size);
    charset[charset_size - 1] = '\0';
    for (const char *p = meta + tl; (p = strchr(p, ';')) != NULL;) {
        p++;
        while (*p == ' ' || *p == '\t')
            p++;
        if (strncasecmp(p, "charset=", 8) == 0) {
            p += 8;
            if (*p == '"')
                p++;
            size_t cl = strcspn(p, "; \t\"");
            if (cl > 0)
                copy_lower(charset, charset_size, p, cl);
            break;
        }
    }
}
