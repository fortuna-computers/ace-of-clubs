/*
 * defs.h - written by hand for Ace of Clubs (not upstream's file).
 *
 * Upstream's Makefile generates this file (target COMMON_DEFINES,
 * src/common/defs.h) from its configuration; this is its output for
 * Frotz 2.55 on a Unix-like system with UTF-8 and the Makefile's defaults, plus
 * NO_BASENAME and NO_STRNDUP: the SDK has no libgen basename or strndup, so the
 * core uses its own missing.c versions.
 */
#ifndef COMMON_DEFINES_H
#define COMMON_DEFINES_H
#define RELEASE_NOTES "Official release."
#define UNIX
#define MAX_UNDO_SLOTS 500
#define MAX_FILE_NAME 80
#define TEXT_BUFFER_SIZE 512
#define INPUT_BUFFER_SIZE 200
#define STACK_SIZE 1024
#define USE_UTF8
#define NO_BASENAME
#define NO_STRNDUP
#endif /* COMMON_DEFINES_H */
