// bookmarks: a list of URL + title pairs and its file (17.2e1), shared by the programs that
// have a Bookmarks menu (ftpwin, gopherwin). The file is text, one bookmark per line:
// URL, a tab, the title, and optionally a tab and a description. The list does not check URLs (it doesn't know the scheme).
#ifndef BOOKMARKS_H
#define BOOKMARKS_H

#include <stdbool.h>
#include <stddef.h>

#define BM_MAX       100   // bookmarks in a list
#define BM_TITLE_MAX 80    // bytes of a title, cut at a UTF-8 boundary
#define BM_DESC_MAX  160   // bytes of a description, cut at a UTF-8 boundary

typedef struct bm_list bm_list;   // opaque

// Every function returns 0 (or the value named) and -1 with errno set on failure.
// EINVAL: a bad index, an empty URL, or a URL with a tab or a newline.

bm_list *bm_new(void);                  // NULL and ENOMEM
void bm_free(bm_list *l);               // NULL is fine

// Replaces the contents with the lines of text. Blank lines are dropped; a line that doesn't
// parse (no tab, or an empty URL) is kept in its place and written back as it was, but is
// never counted or shown. A "\r" before the newline is dropped. Lines past BM_MAX good ones
// are kept the same way.
int bm_parse(bm_list *l, const char *text, size_t len);
// The file text (every line ends with "\n"), malloc'd: the caller frees it. *len is its length.
char *bm_format(const bm_list *l, size_t *len);

// bm_load: a missing file is an empty list (0); a file over 64 KB is EFBIG and an empty list.
// bm_save writes PATH.tmp and renames it over PATH, so a failure leaves the old file.
int bm_load(bm_list *l, const char *path);
int bm_save(const bm_list *l, const char *path);
// Loads home_path like bm_load. When home_path does not exist, loads rom_path instead
// (*from_rom, may be NULL, says which); a missing rom_path too is an empty list and 0. Nothing
// is written: the caller's next bm_save goes to home_path. A home file that exists but fails to
// load returns -1 as bm_load does, with no fallback.
int bm_load_or_default(bm_list *l, const char *home_path, const char *rom_path, bool *from_rom);

// Indexes count only the good lines.
int bm_count(const bm_list *l);
const char *bm_url(const bm_list *l, int i);     // NULL and EINVAL out of range
const char *bm_title(const bm_list *l, int i);   // "" when the title is empty
const char *bm_desc(const bm_list *l, int i);    // "" when there is none; NULL and EINVAL out of range
// Tabs and newlines become spaces, then it is cut at BM_DESC_MAX. "" clears it.
int bm_set_desc(bm_list *l, int i, const char *desc);

// url with the password of its user info left out ("s://u:p@h/x" -> "s://u@h/x"), for showing
// a bookmark on screen. Scheme-neutral: the authority is what follows "://" up to the next
// '/', '?' or '#' (or the end); in it, from the first ':' before the last '@' up to that '@'
// is removed. A URL without "://" or without user info is copied as it is. Cut to size - 1
// bytes at a UTF-8 boundary (size 0 writes nothing). Returns out.
char *bm_url_display(const char *url, char *out, size_t size);

// A tab or newline in title becomes a space; then the title is cut at BM_TITLE_MAX bytes.
// bm_add appends (ENOSPC at BM_MAX, the list unchanged).
int bm_add(bm_list *l, const char *url, const char *title);
int bm_rename(bm_list *l, int i, const char *title);
// delta -1 moves up, +1 down. At an end it changes nothing and returns 0.
int bm_move(bm_list *l, int i, int delta);
int bm_delete(bm_list *l, int i);

#endif
