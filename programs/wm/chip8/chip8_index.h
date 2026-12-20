// chip8_index: the folder index `chip8.txt` and the ROM list (task 14.27d). One line per ROM:
//   FILE MODE IPF QUIRKS TITLE...
// MODE is chip8, schip, xochip or `-` (by the extension); IPF a number or `-` (the mode's
// speed); QUIRKS the `-q` syntax (+name,-name) or `-` (the mode's set); `#` starts a comment.
// Pure text and directory code, host-tested; chip8.c and chip8_pick.c use it.
#ifndef CHIP8_INDEX_H
#define CHIP8_INDEX_H

#include <stdbool.h>
#include <stddef.h>

#define CI_FILE_MAX 64
#define CI_TITLE_MAX 48
#define CI_QUIRKS_MAX 40
#define CI_MAX 64               // ROMs listed in one folder
#define CI_IPF_MAX 50000

typedef struct {
    char file[CI_FILE_MAX];
    char title[CI_TITLE_MAX];
    int mode;                   // CH8_CHIP8..CH8_XOCHIP, -1 by the extension
    int ipf;                    // 0: the mode's default
    char quirks[CI_QUIRKS_MAX]; // "" : the mode's set
} ci_entry;

// Called for each bad line: its number (from 1) and what is wrong.
typedef void (*ci_bad_cb)(int line, const char *why, void *user);

// Parses NUL-ended text into at most max entries; a bad line goes to bad (may be NULL)
// and is skipped. Returns the number of entries.
int ci_parse(const char *text, ci_entry *out, int max, ci_bad_cb bad, void *user);
// The entry for file among the n, NULL when it is not there.
const ci_entry *ci_find(const ci_entry *e, int n, const char *file);

// Mode by name ("chip8", "schip", "xochip"), -1 when unknown. By extension: .sc8 SUPER-CHIP,
// .xo8 XO-CHIP, else CHIP-8.
int ci_mode_named(const char *name);
int ci_mode_of_path(const char *path);
// Applies a comma list of +name / -name to *q. NULL when fine, else the problem.
const char *ci_apply_quirks(const char *list, unsigned *q, char *buf, size_t size);

// True for a ROM name: .ch8 .sc8 .xo8 (case-insensitive).
bool ci_is_rom(const char *name);
// chip8.txt of dir, parsed into out: the entries (0 when there is none or it is unusable).
// Bad lines are reported on stderr as `chip8: chip8.txt:LINE: why`.
int ci_read_index(const char *dir, ci_entry *out, int max);
// The ROMs of dir (titles from its index, else the file name), sorted by title. Returns their
// number, or -1 with errno set when dir can't be read.
int ci_scan(const char *dir, ci_entry *out, int max);

#endif
