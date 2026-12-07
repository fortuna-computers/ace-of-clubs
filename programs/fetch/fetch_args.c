#include "fetch_args.h"

#include <string.h>

// Options and operands may be mixed; "--" ends the options. The only long
// option is --cacert (FILE as the next word, or after '=').
int fetch_parse_args(int argc, char **argv, fetch_args_t *a)
{
    memset(a, 0, sizeof *a);
    int options = 1;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!options || arg[0] != '-' || arg[1] == '\0') {
            if (a->url != NULL)
                return -1;
            a->url = arg;
            continue;
        }
        if (strcmp(arg, "--") == 0) {
            options = 0;
            continue;
        }
        if (arg[1] == '-') {
            if (strncmp(arg, "--cacert=", 9) == 0 && arg[9] != '\0')
                a->cacert = arg + 9;
            else if (strcmp(arg, "--cacert") == 0 && i + 1 < argc)
                a->cacert = argv[++i];
            else
                return -1;
            continue;
        }
        for (const char *f = arg + 1; *f != '\0'; f++) {
            switch (*f) {
            case 'f': a->fail = 1; break;
            case 'i': a->include = 1; break;
            case 'I': a->head = 1; break;
            case 's': a->silent = 1; break;
            case 'v': a->verbose = 1; break;
            case 'L': a->follow = 1; break;
            case 'k': a->insecure = 1; break;
            case 'O': a->remote_name = 1; break;
            case 'o':
            case 'd':
            case 'X':
            case 'H': {
                // The argument is the rest of this word, or the next word.
                const char *value = f[1] != '\0' ? f + 1 : (i + 1 < argc ? argv[++i] : NULL);
                if (value == NULL)
                    return -1;
                if (*f == 'o') {
                    a->out_file = value;
                } else if (*f == 'X') {
                    a->method = value;
                } else if (*f == 'd') {
                    if (a->ndata == FETCH_MAX_DATA)
                        return -1;
                    a->data[a->ndata++] = value;
                } else {
                    if (a->nheaders == FETCH_MAX_HEADERS || strchr(value, ':') == NULL ||
                        strpbrk(value, "\r\n") != NULL)
                        return -1;
                    a->headers[a->nheaders++] = value;
                }
                goto next_word;     // the rest of the word was the value
            }
            default:
                return -1;
            }
        }
    next_word:;
    }
    if (a->url == NULL || (a->out_file != NULL && a->remote_name) || (a->head && a->ndata > 0))
        return -1;
    if (a->method != NULL && a->method[0] == '\0')
        return -1;
    return 0;
}
