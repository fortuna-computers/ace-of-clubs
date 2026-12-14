// ace_regex.h: renames neatvi's regex API (regex.h, regex.c) so it cannot
// clash with the C library's <regex.h>. Included before regex.h by everything
// that uses it, and forced on regex.c by ace_regex.c.
#ifndef ACE_REGEX_H
#define ACE_REGEX_H

#define regcomp ace_re_comp
#define regexec ace_re_exec
#define regerror ace_re_error
#define regfree ace_re_free
#define regex_t ace_re_t
#define regmatch_t ace_re_match_t

#ifndef ACE_REGEX_RENAME_ONLY   // regex.c includes regex.h itself (it has no include guard)
#include "regex.h"
#endif

#endif
