// The Settings app's Date & time and System pages (task 9.4f-b): the checks
// and texts, as plain C, host-tested. The pages only call these.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ace/fs.h>
#include <ace/ntp.h>

// ---- UTC offset: "+HH:MM", minutes east, -12:00..+14:00 ------------------------
bool stx_offset_parse(const char *text, int *minutes);
void stx_offset_format(int minutes, char *out, size_t size);
// The offsets of the drop-down, ascending, and how many.
extern const int stx_offsets[];
extern const int stx_offset_count;
int stx_offset_index(int minutes);   // its place in the list, or -1
// What to add to the clock when the offset goes from one to the other.
long stx_offset_shift(int from_minutes, int to_minutes);

// ---- The clock fields ---------------------------------------------------------
// "YYYY-MM-DD" (2000-2099, a real day) and "HH:MM:SS"; spaces at the ends trimmed.
bool stx_parse_date(const char *text, int *year, int *month, int *day);
bool stx_parse_time(const char *text, int *hour, int *min, int *sec);

// ---- Names -----------------------------------------------------------------------
bool stx_hostname_ok(const char *name);   // 1-32 of letters, digits, '-'; not at either end
bool stx_server_ok(const char *name);     // not empty, no space, fits ACE_NTP_SERVER_MAX

// ---- The bar clock's format ---------------------------------------------------
typedef enum { STX_CLOCK_24, STX_CLOCK_12, STX_CLOCK_CUSTOM } stx_clock_kind;
#define STX_CLOCK_24_FORMAT "%H:%M"
#define STX_CLOCK_12_FORMAT "%I:%M %p"
stx_clock_kind stx_clock_kind_of(const char *format);

// ---- Texts -----------------------------------------------------------------------
// 0 B, 1023 B, 1 KB, 1.5 MB, 29.7 GB (one decimal, none when it is .0).
void stx_size(uint64_t bytes, char *out, size_t size);
// "/sd  FAT32  29.7 GB, 12.1 GB free"; "/sys  ROM  1.5 MB, read-only".
void stx_storage_row(const ace_mount_t *m, char *out, size_t size);
// The NTP state in a line; the last error is shown apart.
void stx_ntp_text(const ace_ntp_status_t *st, char *out, size_t size);
