// files_clip.h: the file manager's internal clipboard: the absolute paths of
// the items Cut or Copied, and whether they were cut. Pure data, no UI; it
// is lost when the program exits.
#ifndef FILES_CLIP_H
#define FILES_CLIP_H

#include <stdbool.h>

typedef struct {
    char **paths;   // n strings, owned
    int n;
    bool cut;
} fclip;

// Replace the contents with copies of paths. -1 and EINVAL (no paths, a
// NULL path) or ENOMEM; the old contents are kept on failure.
int fclip_set(fclip *c, const char *const *paths, int n, bool cut);
void fclip_clear(fclip *c);
bool fclip_empty(const fclip *c);

#endif
