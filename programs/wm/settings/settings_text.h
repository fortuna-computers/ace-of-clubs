// The Settings app's Date & time and System pages (task 9.4f-b): the checks
// and texts, as plain C, host-tested. The pages only call these.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ace/fs.h>
#include <ace/mem.h>
#include <ace/ntp.h>
#include <ace/proc.h>
#include <service.h>

// ---- UTC offset: "+HH:MM", minutes east, -12:00..+14:00 ------------------------
bool stx_offset_parse(const char *text, int *minutes);
void stx_offset_format(int minutes, char *out, size_t size);
// The offsets of the drop-down, ascending, and how many.
extern const int stx_offsets[];
extern const int stx_offset_count;
int stx_offset_index(int minutes);   // its place in the list, or -1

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

// ---- The Processes page (task 9.4g2) --------------------------------------------------------
// "120 KB free of 320 KB, largest 96 KB".
void stx_heap_text(const ace_heap_info_t *h, char *out, size_t size);
// One list row in fixed-width columns (the font is fixed-width, so they line up):
// pid, name, PSRAM, fast RAM, threads, state. Sizes are short ("7.9M", "64K", "0B").
// Every row is STX_PROC_ROW_WIDTH cells; the header has the same columns.
#define STX_PROC_ROW_WIDTH 42
void stx_proc_header(char *out, size_t size);
void stx_proc_row(const ace_proc_info_t *p, char *out, size_t size);
// Kill is allowed for a running process other than init (pid 1).
bool stx_proc_killable(const ace_proc_info_t *p);
// "End process 12 (term)? Its unsaved work is lost.", plus a sentence for the
// window manager and one for self (this program).
void stx_kill_question(const ace_proc_info_t *p, int self, char *out, size_t size);

// ---- RAM drive page (task 9.4h) -------------------------------------------------------------
// The size drop-down's items, in order; the text is the value written to fs.tmp_size.
extern const char *const stx_tmp_sizes[];
enum { STX_TMP_SIZES = 8 };
// Its place in the list (exact text), or -1.
int stx_tmp_size_index(const char *value);
// size_parse accepts it and it is 64K..4M (what ace_fs_ram_create takes).
bool stx_tmp_size_ok(const char *value);
// "/tmp: 1024 KB, 1003 KB free" from the mount list (the ramdisk program's wording), or "No RAM drive".
void stx_tmp_status(const ace_mount_t *m, int n, char *out, size_t size);

// ---- Services page (task 9.13) ----------------------------------------------------
// One list row, fixed-width columns: name, state name, pid (blank when 0), boot
// ("yes" or blank). Uses the pending boot flag, not the running one. Fits 42 cells.
void stx_service_row(const service_info *s, bool boot, char *out, size_t size);
void stx_service_header(char *out, size_t size);
// The boot list (space-separated names) as edited: is name in it; set or clear it.
// The result keeps the other names in order, one space between names, none at the ends.
bool stx_word_has(const char *list, const char *name);
void stx_word_set(const char *list, const char *name, bool on, char *out, size_t size);
// Error text for a failed call: "Can't start telnetd: init is not answering."
void stx_service_error(const char *verb, const char *name, int err, char *out, size_t size);

// ---- Memory page (task 9.28b) -----------------------------------------------------------------
// "1234 KB" (rounded: (bytes + 512) / 1024), "12.3 MB" above 9999 KB.
void stx_mem_kb(size_t bytes, char *out, size_t size);
// "SRAM 512 KB: 120 KB free, largest 96 KB".
void stx_mem_title(const char *name, size_t total, const ace_heap_info_t *h, char *out, size_t size);
// The PSRAM by process bar: the running processes by PSRAM use, largest first (ties by pid);
// up to 4 by name, else the 3 biggest and "Others"; a name two shown processes share becomes
// "name (pid)"; then "Not programs" (what PSRAM holds beyond Free and the processes) and the
// PSRAM part of kind free ("Free"). Returns how many parts it wrote into out (at most max).
int stx_mem_by_process(const ace_proc_info_t *rows, int n, const ace_mem_part_t *psram, int np,
                       ace_mem_part_t *out, int max);
// The card's palette indices of the bar's colors, and the marks for the other kinds.
#define STX_MEM_FRAGMENTED (-2)   // drawn as dots
#define STX_MEM_FREE       (-1)   // drawn as the black of the bar's inside
// One color per part: used parts take 8, 9, 3, 6, 12, 14 in order (then 14 again).
void stx_mem_colors(const ace_mem_part_t *parts, int n, int *colors);

// ---- Screen saver page (task 9.29c) -------------------------------------------------------------
#define STX_SAVER_NAME_MAX 32
#define STX_SAVERS_MAX 16
// A plain file name the WM accepts: letters, digits, '.', '_', '-'; not "." or "..", under 32 chars.
bool stx_saver_name_ok(const char *name);
// The names of the files in two folders (a missing folder counts as empty), merged, sorted, with
// no repeats and no unfit names. Returns how many it wrote (at most max).
int stx_saver_list(const char *dir_a, const char *dir_b, char names[][STX_SAVER_NAME_MAX], int max);
// "starfield" -> "Starfield".
void stx_saver_label(const char *name, char *out, size_t size);
// The "Start after" items, in minutes, and the place of a file value in them (-1: not there).
extern const int stx_saver_minutes[];
enum { STX_SAVER_MINUTES = 9 };
int stx_saver_minutes_index(const char *value);
// The item for a value the list lacks: "Custom (7 minutes)"; "Custom (0 = off)" for 0.
void stx_saver_custom_text(const char *value, char *out, size_t size);
