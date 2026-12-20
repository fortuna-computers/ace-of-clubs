// rss: private to the library (and its host test).
#pragma once
#include <time.h>

// RFC 822 ("Sat, 19 Dec 2026 14:05:00 +0000") or RFC 3339 ("2026-12-19T14:05:00Z")
// date to UTC seconds. 0, or -1 when s is neither (out is left alone).
int rss__date(const char *s, time_t *out);
