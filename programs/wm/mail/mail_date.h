// mail_date: IMAP's INTERNALDATE as seconds since the epoch.
#ifndef MAIL_DATE_H
#define MAIL_DATE_H

#include <stdint.h>

// "17-Jul-1996 02:44:25 -0700" (leading blanks allowed) -> seconds since the epoch (UTC).
// 0 for anything that does not parse.
int64_t mail_parse_internaldate(const char *s);

#endif
