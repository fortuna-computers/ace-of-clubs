// zcode_index: the story index `zcode.txt` that sits in a story folder (task 14.28e). One line
// per story, `FILE TITLE...`; blank lines and lines starting with `#` are skipped. Pure text
// parsing, so it is host-tested; zpick.c reads the file and the folder.
#ifndef ZCODE_INDEX_H
#define ZCODE_INDEX_H

#define ZI_FILE_MAX 64
#define ZI_TITLE_MAX 96

typedef struct {
    char file[ZI_FILE_MAX];
    char title[ZI_TITLE_MAX];
} zi_entry;

// Called for each line that is not a story line: its number (from 1) and what is wrong.
typedef void (*zi_bad_cb)(int line, const char *why, void *user);

// Parses NUL-ended text into at most max entries; a bad line goes to bad (may be NULL) and is
// skipped. Returns the number of entries.
int zi_parse(const char *text, zi_entry *out, int max, zi_bad_cb bad, void *user);
// The title of file among the n entries (exact name), NULL when it is not there.
const char *zi_title(const zi_entry *e, int n, const char *file);
// True for a name with a story extension: .z1-.z8, .zblorb, .zlb (case-insensitive).
int zi_is_story(const char *name);

#endif
