#include "nc_args.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

// A whole decimal number in min..max, or -1.
static long number(const char *text, long min, long max)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    return end != text && *end == '\0' && errno == 0 && n >= min && n <= max ? n : -1;
}

// "P" or "LO-HI" (the range only when allowed).
static int parse_ports(const char *text, int range_ok, nc_args_t *a)
{
    const char *dash = strchr(text, '-');
    if (dash == NULL) {
        long p = number(text, 1, 65535);
        a->port_lo = a->port_hi = (int)p;
        return p < 0 ? -1 : 0;
    }
    if (!range_ok)
        return -1;
    char lo[8];
    size_t n = (size_t)(dash - text);
    if (n == 0 || n >= sizeof lo)
        return -1;
    memcpy(lo, text, n);
    lo[n] = '\0';
    long l = number(lo, 1, 65535), h = number(dash + 1, 1, 65535);
    if (l < 0 || h < 0 || h < l)
        return -1;
    a->port_lo = (int)l;
    a->port_hi = (int)h;
    return 0;
}

int nc_parse_args(int argc, char **argv, nc_args_t *a)
{
    memset(a, 0, sizeof *a);
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
        for (const char *f = argv[i] + 1; *f != '\0'; f++) {
            switch (*f) {
            case 'l': a->listen = 1; break;
            case 'u': a->udp = 1; break;
            case 'v': a->verbose = 1; break;
            case 'z': a->scan = 1; break;
            case '4':
            case '6':
                if (a->family != 0 && a->family != *f - '0')
                    return -1;
                a->family = *f - '0';
                break;
            case 'w': {
                // -w SECS, or -wSECS
                const char *value = f[1] != '\0' ? f + 1 : (i + 1 < argc ? argv[++i] : NULL);
                long w = value == NULL ? -1 : number(value, 1, 86400);
                if (w < 0)
                    return -1;
                a->timeout = (int)w;
                f += strlen(f) - 1;   // the rest of this word was the value or ignored
                break;
            }
            default:
                return -1;
            }
        }
    }
    if (a->scan && (a->listen || a->udp))
        return -1;
    int rest = argc - i;
    if (a->listen) {
        if (rest != 1)
            return -1;
        return parse_ports(argv[i], 0, a);
    }
    if (rest != 2)
        return -1;
    a->host = argv[i];
    return parse_ports(argv[i + 1], a->scan, a);
}
