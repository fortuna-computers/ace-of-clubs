// ide_seq.c -- a run's command queue (task 14.24e); see ide_seq.h.
#include "ide_seq.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ide_seq_init(ide_seq *s, ide_seq_kind kind)
{
    memset(s, 0, sizeof *s);
    s->kind = kind;
}

static char *copy(const char *s)
{
    size_t n = strlen(s) + 1;
    char *c = malloc(n);
    if (c != NULL)
        memcpy(c, s, n);
    return c;
}

int ide_seq_push(ide_seq *s, const char *step, char *const argv[])
{
    if (step == NULL || step[0] == '\0' || argv == NULL || argv[0] == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (s->n >= IDE_SEQ_MAX) {
        errno = ENOSPC;
        return -1;
    }
    int argc = 0;
    while (argv[argc] != NULL)
        argc++;
    if (argc > IDE_SEQ_ARGS) {
        errno = E2BIG;
        return -1;
    }
    char **dst = s->argv[s->n];
    for (int i = 0; i < argc; i++) {
        dst[i] = copy(argv[i]);
        if (dst[i] == NULL) {
            while (i-- > 0) {
                free(dst[i]);
                dst[i] = NULL;
            }
            errno = ENOMEM;
            return -1;
        }
    }
    dst[argc] = NULL;
    snprintf(s->step[s->n], sizeof s->step[s->n], "%s", step);
    s->n++;
    return 0;
}

char *const *ide_seq_current(const ide_seq *s, const char **step)
{
    if (s->cur >= s->n)
        return NULL;
    if (step != NULL)
        *step = s->step[s->cur];
    return s->argv[s->cur];
}

bool ide_seq_exited(ide_seq *s, int code, char *line, size_t size)
{
    line[0] = '\0';
    if (s->cur >= s->n)
        return false;
    int done = s->cur++;
    if (code == 0 && s->cur < s->n)
        return true;
    int files = 0;   // Build: the arguments after "tl gen"
    while (s->argv[done][files] != NULL)
        files++;
    files = files > 2 ? files - 2 : 0;
    if (s->kind == IDE_SEQ_GIT && code != 0)
        snprintf(line, size, "[git failed: %s, exit %d]", s->step[done], code);
    else if (s->kind == IDE_SEQ_CHECK)
        snprintf(line, size, code == 0 ? "[check passed]" : "[check failed]");
    else if (s->kind == IDE_SEQ_BUILD && code == 0)
        snprintf(line, size, "[built %d file%s]", files, files == 1 ? "" : "s");
    else if (s->kind == IDE_SEQ_BUILD)
        snprintf(line, size, "[build failed]");
    else
        snprintf(line, size, "[exited %d]", code);
    s->cur = s->n;
    return false;
}

void ide_seq_free(ide_seq *s)
{
    for (int i = 0; i < s->n; i++)
        for (char **a = s->argv[i]; *a != NULL; a++)
            free(*a);
    ide_seq_init(s, s->kind);
}
