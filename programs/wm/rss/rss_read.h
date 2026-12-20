// rss_read: which items of which feeds were read (17.14c). Items and feeds are remembered by
// a 64-bit hash (FNV-1a) of the feed URL and of the item key, so the file stays small. At most
// RSS_READ_PER_FEED items are kept for a feed; the oldest is dropped first.
#ifndef RSS_READ_H
#define RSS_READ_H

#include <stdbool.h>

#define RSS_READ_PER_FEED 500

typedef struct rss_read rss_read;   // opaque

rss_read *rss_read_new(void);       // NULL and ENOMEM
void rss_read_free(rss_read *r);    // NULL is fine

// A missing file is an empty list (0). Bad lines are dropped. -1 and errno on a read error
// (the list is then empty).
int rss_read_load(rss_read *r, const char *path);
// Writes PATH.tmp and renames it over PATH (a failure keeps the old file); clears the dirty flag.
int rss_read_save(rss_read *r, const char *path);

// An item with an empty key is never stored: it is always unread.
bool rss_read_is(const rss_read *r, const char *feed_url, const char *key);
// 0, or -1 and ENOMEM. Setting what is already set changes nothing.
int rss_read_set(rss_read *r, const char *feed_url, const char *key, bool read);
// Changed since the last load or save.
bool rss_read_dirty(const rss_read *r);

#endif
