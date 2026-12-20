// mail_folders: see mail_folders.h.
#include "mail_folders.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// A node while the tree is built: its full name picks the parent.
typedef struct {
    int folder;
    int parent;             // index in the node array, -1: top level
    int rank;
    char full[256];
    const char *last;       // points into full
} node_t;

static int rank_of(const imap_folder_t *f)
{
    if (f == NULL)
        return 6;
    if (strcasecmp(f->name, "INBOX") == 0)
        return 0;
    if (f->attrs & IMAP_L_DRAFTS)
        return 1;
    if (f->attrs & IMAP_L_SENT)
        return 2;
    if (f->attrs & (IMAP_L_ARCHIVE | IMAP_L_ALL))
        return 3;
    if (f->attrs & IMAP_L_TRASH)
        return 4;
    if (f->attrs & IMAP_L_JUNK)
        return 5;
    return 6;
}

static int find_full(const node_t *v, size_t n, const char *full)
{
    for (size_t i = 0; i < n; i++)
        if (strcmp(v[i].full, full) == 0)
            return (int)i;
    return -1;
}

// Adds a node for a name (and the parents it lacks). Returns its index, -1 on ENOMEM.
static int add_node(node_t **v, size_t *n, size_t *cap, const char *full, char delim, int folder,
                    const imap_folder_t *f)
{
    int have = find_full(*v, *n, full);
    if (have >= 0) {
        if (folder >= 0) {                  // a parent made earlier, now listed itself
            (*v)[have].folder = folder;
            (*v)[have].rank = rank_of(f);
        }
        return have;
    }
    int parent = -1;
    const char *last = full;
    const char *cut = delim != '\0' ? strrchr(full, delim) : NULL;
    if (cut != NULL && cut != full) {
        char up[256];
        snprintf(up, sizeof up, "%.*s", (int)(cut - full), full);
        parent = add_node(v, n, cap, up, delim, -1, NULL);
        if (parent < 0)
            return -1;
        last = cut + 1;
    }
    if (*n == *cap) {
        size_t c = *cap != 0 ? *cap * 2 : 32;
        node_t *q = realloc(*v, c * sizeof **v);
        if (q == NULL) {
            errno = ENOMEM;
            return -1;
        }
        *v = q;
        *cap = c;
    }
    node_t *x = &(*v)[(*n)++];
    x->folder = folder;
    x->parent = parent;
    x->rank = rank_of(f);
    snprintf(x->full, sizeof x->full, "%s", full);
    x->last = x->full + (last - full);
    return (int)(*n - 1);
}

static int cmp(const void *pa, const void *pb, void *arg)
{
    const node_t *v = arg;
    const node_t *a = &v[*(const int *)pa], *b = &v[*(const int *)pb];
    if (a->rank != b->rank)
        return a->rank - b->rank;
    int c = strcasecmp(a->last, b->last);
    return c != 0 ? c : strcmp(a->last, b->last);
}

// Emits the children of parent, sorted, each followed by its own children.
static int emit(const node_t *v, size_t n, int parent, int depth, int *scratch, fnode_t *out, size_t *nout)
{
    size_t k = 0;
    for (size_t i = 0; i < n; i++)
        if (v[i].parent == parent)
            scratch[k++] = (int)i;
    // qsort_r's argument order differs between libcs: sort with a small insertion sort.
    for (size_t i = 1; i < k; i++) {
        int x = scratch[i];
        size_t j = i;
        while (j > 0 && cmp(&scratch[j - 1], &x, (void *)v) > 0) {
            scratch[j] = scratch[j - 1];
            j--;
        }
        scratch[j] = x;
    }
    // scratch is shared by the levels below: copy this level's order first.
    int mine[k > 0 ? k : 1];
    memcpy(mine, scratch, k * sizeof mine[0]);
    for (size_t i = 0; i < k; i++) {
        fnode_t *o = &out[(*nout)++];
        o->folder = v[mine[i]].folder;
        o->depth = depth;
        snprintf(o->name, sizeof o->name, "%s", v[mine[i]].last);
        emit(v, n, mine[i], depth + 1, scratch, out, nout);
    }
    return 0;
}

int folders_tree(const imap_folder_t *f, size_t n, fnode_t **out, size_t *nout)
{
    node_t *v = NULL;
    size_t nv = 0, cap = 0;
    for (size_t i = 0; i < n; i++)
        if (add_node(&v, &nv, &cap, f[i].name, f[i].delim, (int)i, &f[i]) < 0) {
            free(v);
            return -1;
        }
    fnode_t *o = calloc(nv != 0 ? nv : 1, sizeof *o);
    int *scratch = calloc(nv != 0 ? nv : 1, sizeof *scratch);
    if (o == NULL || scratch == NULL) {
        free(o);
        free(scratch);
        free(v);
        errno = ENOMEM;
        return -1;
    }
    *nout = 0;
    emit(v, nv, -1, 0, scratch, o, nout);
    free(scratch);
    free(v);
    *out = o;
    return 0;
}

static const struct {
    unsigned attrs[2];          // tried in this order (0: none)
    const char *names[4];
} roles[] = {
    [FR_TRASH] = { { IMAP_L_TRASH, 0 }, { "[Gmail]/Trash", "Trash", "INBOX.Trash", NULL } },
    [FR_ARCHIVE] = { { IMAP_L_ARCHIVE, IMAP_L_ALL }, { "Archive", NULL } },
    [FR_DRAFTS] = { { IMAP_L_DRAFTS, 0 }, { "Drafts", "INBOX.Drafts", NULL } },
    [FR_SENT] = { { IMAP_L_SENT, 0 }, { "Sent", "INBOX.Sent", NULL } },
};

int folders_find_role(const imap_folder_t *f, size_t n, folder_role_t role)
{
    if ((unsigned)role >= sizeof roles / sizeof roles[0])
        return -1;
    for (int a = 0; a < 2; a++) {
        if (roles[role].attrs[a] == 0)
            continue;
        for (size_t i = 0; i < n; i++)
            if ((f[i].attrs & roles[role].attrs[a]) && !(f[i].attrs & IMAP_L_NOSELECT))
                return (int)i;
    }
    for (int k = 0; roles[role].names[k] != NULL; k++)
        for (size_t i = 0; i < n; i++)
            if (!(f[i].attrs & IMAP_L_NOSELECT) && strcasecmp(f[i].name, roles[role].names[k]) == 0)
                return (int)i;
    return -1;
}
