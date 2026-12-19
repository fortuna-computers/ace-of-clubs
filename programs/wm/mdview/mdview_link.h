// mdview_link.h: what a Markdown link points to (pure string work, host-tested).
#ifndef MDVIEW_LINK_H
#define MDVIEW_LINK_H

#include <stddef.h>

typedef enum {
    ML_ANCHOR,   // "#section": a heading of this page
    ML_MD,       // a relative path to a ".md", ".html" or ".htm" file, maybe with "#section"
    ML_OTHER,    // a URL ("https:", "mailto:"...), another file type, an empty link
} ml_kind;

// target as written in the page. For ML_MD, *path_len is the length of the path before any '#'.
ml_kind ml_classify(const char *target, size_t *path_len);

#endif
