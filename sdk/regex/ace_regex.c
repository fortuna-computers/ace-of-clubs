// neatvi's regex.c, unchanged, compiled with its symbols renamed. Its warnings
// (unused parameters, a fall-through, a sign compare) are not ours to fix.
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define ACE_REGEX_RENAME_ONLY
#include "ace_regex.h"
#include "regex.c"
