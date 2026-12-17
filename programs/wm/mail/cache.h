// cache: the mail client's header cache, one file per folder (8.18e).
// Pure file I/O and list handling: no UI, no network. The file is
//   MAILIDX1 <TAB> <uidvalidity>
//   <uid> <TAB> <flags> <TAB> <date> <TAB> <from> <TAB> <subject>     (one line per message)
// in ascending UID order. Text fields never hold tabs or line breaks (they become spaces).
#ifndef MAIL_CACHE_H
#define MAIL_CACHE_H

#include <stddef.h>
#include <stdint.h>

#define CACHE_MAX_MSGS 500      // per folder; the lowest UIDs are dropped first
#define CACHE_FROM_MAX 96
#define CACHE_SUBJECT_MAX 160

typedef struct {
    uint32_t uid;
    uint32_t flags;             // IMAP_F_* (sdk/mail/imap_parse.h)
    int64_t date;               // seconds since the epoch (0: unknown)
    char from[CACHE_FROM_MAX];  // display text for the list
    char subject[CACHE_SUBJECT_MAX];
} cache_msg_t;

typedef struct {
    uint32_t uidvalidity;       // 0: nothing cached yet
    cache_msg_t *msg;           // ascending by uid
    size_t n, cap;
} cache_t;

// Fills path with root/<user>/<folder>.idx; user and the folder's raw name (as the server
// sent it) have '/' and every byte outside [A-Za-z0-9._@+-] written as %XX (a leading '.'
// too). 0, or -1 with errno ENAMETOOLONG / EINVAL (empty user or folder).
int cache_path(char *path, size_t n, const char *root, const char *user, const char *folder_raw);

// Reads the file into *c. A missing file gives an empty cache and 0; an unreadable or corrupt
// one gives an empty cache, a line on stderr naming the file and the problem, and 0.
// -1 only for ENOMEM. Free with cache_free.
int cache_load(const char *path, cache_t *c);

// Writes *c to path through path.tmp and rename, making missing parent directories.
// 0, or -1 with errno (the temp file is removed).
int cache_save(const char *path, const cache_t *c);

// Adds the messages whose UID is not cached yet (the list may be in any order; text is
// cleaned), then drops the lowest UIDs past CACHE_MAX_MSGS. Returns how many were added, or -1 (ENOMEM).
int cache_merge_headers(cache_t *c, const cache_msg_t *msgs, size_t n);

// Sets the flags of one cached message. 0, or -1 with errno ENOENT.
int cache_set_flags(cache_t *c, uint32_t uid, uint32_t flags);

// Keeps only the messages whose UID is in uids (the server's current list, any order).
// Returns how many were dropped.
size_t cache_drop_missing(cache_t *c, const uint32_t *uids, size_t n);

// Removes one message. 0, or -1 with errno ENOENT.
int cache_remove(cache_t *c, uint32_t uid);

// Empties the cache and records the folder's new UIDVALIDITY.
void cache_reset(cache_t *c, uint32_t uidvalidity);

// The highest cached UID, 0 if empty.
uint32_t cache_top_uid(const cache_t *c);

void cache_free(cache_t *c);

#endif
