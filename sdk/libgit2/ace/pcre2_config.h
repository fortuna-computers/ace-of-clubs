/* PCRE2's build settings for the Ace (task 14.24b), the values libgit2's
 * deps/pcre2/CMakeLists.txt and cmake/SelectRegex.cmake give it. Upstream
 * reads them from a generated config.h; that name clashes with libgit2's
 * src/libgit2/config.h, so they come from here, through compat.h. */
#ifndef ACE_PCRE2_CONFIG_H
#define ACE_PCRE2_CONFIG_H
#define PCRE2_CODE_UNIT_WIDTH 8
#define PCRE2_STATIC 1
#define PCRE2_EXPORT
#define SUPPORT_PCRE2_8 1
#define SUPPORT_UNICODE 1
#define HAVE_ASSERT_H 1
#define HAVE_DIRENT_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_BUILTIN_MUL_OVERFLOW 1
#define HAVE_BUILTIN_UNREACHABLE 1
#define LINK_SIZE 2
#define HEAP_LIMIT 20000000
#define MATCH_LIMIT 10000000
#define MATCH_LIMIT_DEPTH MATCH_LIMIT
#define MAX_VARLOOKBEHIND 255
#define NEWLINE_DEFAULT 2   /* LF */
#define PARENS_NEST_LIMIT 250
#define MAX_NAME_SIZE 128
#define MAX_NAME_COUNT 10000
#endif
