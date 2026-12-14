// files_clip.c: see files_clip.h.
#include "files_clip.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int fclip_set(fclip *c, const char *const *paths, int n, bool cut)
{
    if (n <= 0 || paths == NULL) {
        errno = EINVAL;
        return -1;
    }
    char **copy = calloc((size_t)n, sizeof *copy);
    if (copy == NULL)
        return -1;
    for (int i = 0; i < n; i++) {
        copy[i] = paths[i] != NULL ? strdup(paths[i]) : NULL;
        if (copy[i] == NULL) {
            int err = paths[i] != NULL ? ENOMEM : EINVAL;
            for (int k = 0; k < i; k++)
                free(copy[k]);
            free(copy);
            errno = err;
            return -1;
        }
    }
    fclip_clear(c);
    c->paths = copy;
    c->n = n;
    c->cut = cut;
    return 0;
}

void fclip_clear(fclip *c)
{
    for (int i = 0; i < c->n; i++)
        free(c->paths[i]);
    free(c->paths);
    c->paths = NULL;
    c->n = 0;
    c->cut = false;
}

bool fclip_empty(const fclip *c)
{
    return c->n == 0;
}
