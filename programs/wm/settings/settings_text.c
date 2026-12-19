#include <errno.h>
#include "settings_text.h"
#include <size_util.h>

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ---- UTC offset ---------------------------------------------------------------------

#define H(h) ((h) * 60)
const int stx_offsets[] = {
    H(-12), H(-11), H(-10), -9 * 60 - 30, H(-9), H(-8), H(-7), H(-6), H(-5), H(-4),
    -3 * 60 - 30, H(-3), H(-2), H(-1), 0, H(1), H(2), H(3), 3 * 60 + 30, H(4), 4 * 60 + 30,
    H(5), 5 * 60 + 30, 5 * 60 + 45, H(6), 6 * 60 + 30, H(7), H(8), 8 * 60 + 45, H(9),
    9 * 60 + 30, H(10), 10 * 60 + 30, H(11), H(12), 12 * 60 + 45, H(13), H(14),
};
const int stx_offset_count = sizeof stx_offsets / sizeof stx_offsets[0];

bool stx_offset_parse(const char *text, int *minutes)
{
    if (strlen(text) != 6 || (text[0] != '+' && text[0] != '-') || text[3] != ':')
        return false;
    for (int i = 1; i < 6; i++)
        if (i != 3 && !isdigit((unsigned char)text[i]))
            return false;
    int h = (text[1] - '0') * 10 + (text[2] - '0'), m = (text[4] - '0') * 10 + (text[5] - '0');
    int total = h * 60 + m;
    if (m > 59 || (text[0] == '-' ? total > 12 * 60 : total > 14 * 60))
        return false;
    *minutes = text[0] == '-' ? -total : total;
    return true;
}

void stx_offset_format(int minutes, char *out, size_t size)
{
    int a = minutes < 0 ? -minutes : minutes;
    snprintf(out, size, "%c%02d:%02d", minutes < 0 ? '-' : '+', a / 60, a % 60);
}

int stx_offset_index(int minutes)
{
    for (int i = 0; i < stx_offset_count; i++)
        if (stx_offsets[i] == minutes)
            return i;
    return -1;
}

// ---- The clock fields -----------------------------------------------------------------

static void trimmed(const char *text, char *out, size_t size)
{
    while (*text == ' ')
        text++;
    snprintf(out, size, "%s", text);
    size_t n = strlen(out);
    while (n > 0 && out[n - 1] == ' ')
        out[--n] = '\0';
}

// "dd<sep>dd<sep>dd" style: widths of each number, and the separator.
static bool numbers(const char *s, const int *widths, int count, char sep, int *out)
{
    for (int k = 0; k < count; k++) {
        out[k] = 0;
        for (int i = 0; i < widths[k]; i++, s++) {
            if (!isdigit((unsigned char)*s))
                return false;
            out[k] = out[k] * 10 + (*s - '0');
        }
        if (k < count - 1 && *s++ != sep)
            return false;
    }
    return *s == '\0';
}

bool stx_parse_date(const char *text, int *year, int *month, int *day)
{
    char s[16];
    trimmed(text, s, sizeof s);
    static const int widths[] = { 4, 2, 2 };
    int v[3];
    if (!numbers(s, widths, 3, '-', v) || v[0] < 2000 || v[0] > 2099 || v[1] < 1 || v[1] > 12)
        return false;
    static const int days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int max = days[v[1] - 1] + (v[1] == 2 && v[0] % 4 == 0);   // 2000-2099: every 4th is leap
    if (v[2] < 1 || v[2] > max)
        return false;
    *year = v[0];
    *month = v[1];
    *day = v[2];
    return true;
}

bool stx_parse_time(const char *text, int *hour, int *min, int *sec)
{
    char s[16];
    trimmed(text, s, sizeof s);
    static const int widths[] = { 2, 2, 2 };
    int v[3];
    if (!numbers(s, widths, 3, ':', v) || v[0] > 23 || v[1] > 59 || v[2] > 59)
        return false;
    *hour = v[0];
    *min = v[1];
    *sec = v[2];
    return true;
}

// ---- Names ------------------------------------------------------------------------------

bool stx_hostname_ok(const char *name)
{
    size_t n = strlen(name);
    if (n < 1 || n > 32 || name[0] == '-' || name[n - 1] == '-')
        return false;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)name[i]) && name[i] != '-')
            return false;
    return true;
}

bool stx_server_ok(const char *name)
{
    size_t n = strlen(name);
    if (n < 1 || n > ACE_NTP_SERVER_MAX)
        return false;
    for (size_t i = 0; i < n; i++)
        if (isspace((unsigned char)name[i]))
            return false;
    return true;
}

stx_clock_kind stx_clock_kind_of(const char *format)
{
    if (strcmp(format, STX_CLOCK_24_FORMAT) == 0)
        return STX_CLOCK_24;
    if (strcmp(format, STX_CLOCK_12_FORMAT) == 0)
        return STX_CLOCK_12;
    return STX_CLOCK_CUSTOM;
}

// ---- Texts --------------------------------------------------------------------------------

void stx_size(uint64_t bytes, char *out, size_t size)
{
    static const char *const units[] = { "B", "KB", "MB", "GB", "TB" };
    if (bytes < 1024) {
        snprintf(out, size, "%u B", (unsigned)bytes);
        return;
    }
    int u = 0;
    uint64_t tenths = bytes * 10;   // the value in tenths of the unit, rounded
    while (tenths >= 10240 && u < 4) {
        tenths = (tenths + 512) / 1024;
        u++;
    }
    if (tenths % 10 == 0)
        snprintf(out, size, "%u %s", (unsigned)(tenths / 10), units[u]);
    else
        snprintf(out, size, "%u.%u %s", (unsigned)(tenths / 10), (unsigned)(tenths % 10), units[u]);
}

void stx_storage_row(const ace_mount_t *m, char *out, size_t size)
{
    char total[16], room[16];
    stx_size(m->size, total, sizeof total);
    if (m->read_only) {
        snprintf(out, size, "%s  %s  %s, read-only", m->path, m->type, total);
    } else {
        stx_size(m->free, room, sizeof room);
        snprintf(out, size, "%s  %s  %s, %s free", m->path, m->type, total, room);
    }
}

void stx_ntp_text(const ace_ntp_status_t *st, char *out, size_t size)
{
    switch (st->state) {
    case ACE_NTP_OFF:
        snprintf(out, size, "NTP is off");
        break;
    case ACE_NTP_NO_OFFSET:
        snprintf(out, size, "Set the UTC offset first");
        break;
    case ACE_NTP_WAITING:
        snprintf(out, size, "Waiting for %s", st->server);
        break;
    case ACE_NTP_SYNCED: {
        time_t t = (time_t)st->last_sync;   // UTC; the zone (TZ) makes it local
        struct tm tm;
        char when[24] = "";
        if (localtime_r(&t, &tm) != NULL)
            strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
        snprintf(out, size, "Synced %s", when);
        break; }
    }
}

// ---- The Processes page ----------------------------------------------------------------------

void stx_heap_text(const ace_heap_info_t *h, char *out, size_t size)
{
    // Short on purpose: the label beside the bar is 240 px wide (the total is what the bar's
    // full length means).
    char room[16], big[16];
    stx_size(h->free, room, sizeof room);
    stx_size(h->largest, big, sizeof big);
    snprintf(out, size, "%s free, largest %s", room, big);
}

// stx_size squeezed into 5 cells: "7.9M", "64K", "1023K", "0B".
static void short_size(uint64_t bytes, char *out, size_t size)
{
    char text[12];
    stx_size(bytes, text, sizeof text);
    char *space = strchr(text, ' ');
    char unit = space[1];
    *space = '\0';
    if (strlen(text) + 1 > 5) {   // "1023.5": drop the decimals
        char *dot = strchr(text, '.');
        if (dot != NULL)
            *dot = '\0';
    }
    snprintf(out, size, "%s%c", text, unit);
}

#define ROW_FORMAT "%4s %-15s %5s %5s %2s %-6s"

void stx_proc_header(char *out, size_t size)
{
    snprintf(out, size, ROW_FORMAT, "PID", "NAME", "PSRAM", "FAST", "TH", "STATE");
}

void stx_proc_row(const ace_proc_info_t *p, char *out, size_t size)
{
    char pid[16], psram[16], fast[16], threads[16];
    snprintf(pid, sizeof pid, "%d", p->pid);
    snprintf(threads, sizeof threads, "%d", p->threads);
    short_size(p->mem_psram, psram, sizeof psram);
    short_size(p->mem_fast, fast, sizeof fast);
    const char *state = p->state == ACE_PROC_RUNNING ? "run"
                        : p->state == ACE_PROC_EXITED ? "exited"
                        : p->state == ACE_PROC_KILLED ? "killed" : "?";
    char name[ACE_PROC_NAME_MAX + 1];
    snprintf(name, sizeof name, "%s", p->name);
    snprintf(out, size, ROW_FORMAT, pid, name, psram, fast, threads, state);
}

bool stx_proc_killable(const ace_proc_info_t *p)
{
    return p->state == ACE_PROC_RUNNING && p->pid != 1;
}

void stx_kill_question(const ace_proc_info_t *p, int self, char *out, size_t size)
{
    int n = snprintf(out, size, "End process %d (%s)? Its unsaved work is lost.", p->pid, p->name);
    if (strcmp(p->name, "wm") == 0 && n >= 0 && (size_t)n < size)
        n += snprintf(out + n, size - n, " Every window closes, this one too.");
    if (p->pid == self && n >= 0 && (size_t)n < size)
        snprintf(out + n, size - n, " This closes Settings.");
}

// ---- Services page ----------------------------------------------------------------

#define SERVICE_ROW_FORMAT "%-15s %-8s %5s %s"

void stx_service_header(char *out, size_t size)
{
    snprintf(out, size, SERVICE_ROW_FORMAT, "NAME", "STATE", "PID", "BOOT");
}

void stx_service_row(const service_info *s, bool boot, char *out, size_t size)
{
    char pid[16] = "";
    if (s->pid != 0)
        snprintf(pid, sizeof pid, "%d", s->pid);
    snprintf(out, size, SERVICE_ROW_FORMAT, s->name, service_state_name(s->state), pid,
             boot ? "yes" : "");
}

// Calls fn(start, length) for each space-separated word of list.
static bool word_at(const char **p, const char **start, size_t *len)
{
    while (**p == ' ')
        (*p)++;
    if (**p == '\0')
        return false;
    *start = *p;
    while (**p != '\0' && **p != ' ')
        (*p)++;
    *len = (size_t)(*p - *start);
    return true;
}

bool stx_word_has(const char *list, const char *name)
{
    const char *p = list, *w;
    size_t len;
    while (word_at(&p, &w, &len))
        if (len == strlen(name) && strncmp(w, name, len) == 0)
            return true;
    return false;
}

void stx_word_set(const char *list, const char *name, bool on, char *out, size_t size)
{
    if (size == 0)
        return;
    size_t used = 0;
    bool seen = false;
    const char *p = list, *w;
    size_t len;
    out[0] = '\0';
    while (word_at(&p, &w, &len)) {
        bool same = len == strlen(name) && strncmp(w, name, len) == 0;
        if (same && (!on || seen))
            continue;   // removed, or a duplicate
        seen = seen || same;
        int n = snprintf(out + used, size - used, "%s%.*s", used ? " " : "", (int)len, w);
        if (n < 0 || (size_t)n >= size - used)
            return;
        used += (size_t)n;
    }
    if (on && !seen)
        snprintf(out + used, size - used, "%s%s", used ? " " : "", name);
}

void stx_service_error(const char *verb, const char *name, int err, char *out, size_t size)
{
    const char *why;
    switch (err) {
    case ECONNREFUSED: why = "init is not answering"; break;
    case ETIMEDOUT:    why = "init did not reply in time"; break;
    case ENOENT:       why = "no such service"; break;
    case EALREADY:     why = "it is already running"; break;
    default:           why = strerror(err); break;
    }
    snprintf(out, size, "Can't %s %s: %s.", verb, name, why);
}

// ---- RAM drive page ---------------------------------------------------------------------------

const char *const stx_tmp_sizes[STX_TMP_SIZES] = { "64K", "128K", "256K", "512K", "1M", "2M", "3M", "4M" };

int stx_tmp_size_index(const char *value)
{
    for (int i = 0; i < STX_TMP_SIZES; i++)
        if (strcmp(value, stx_tmp_sizes[i]) == 0)
            return i;
    return -1;
}

bool stx_tmp_size_ok(const char *value)
{
    uint32_t bytes;
    return size_parse(value, &bytes) == 0 && bytes >= 64u * 1024 && bytes <= 4u * 1024 * 1024;
}

void stx_tmp_status(const ace_mount_t *m, int n, char *out, size_t size)
{
    for (int i = 0; i < n; i++)
        if (strcmp(m[i].path, "/tmp") == 0) {
            snprintf(out, size, "/tmp: %u KB, %u KB free", (unsigned)(m[i].size / 1024),
                     (unsigned)(m[i].free / 1024));
            return;
        }
    snprintf(out, size, "No RAM drive");
}

// ---- Memory page (task 9.28b) -----------------------------------------------------------------

void stx_mem_kb(size_t bytes, char *out, size_t size)
{
    size_t kb = (bytes + 512) / 1024;
    if (kb <= 9999) {
        snprintf(out, size, "%zu KB", kb);
        return;
    }
    size_t tenths = (kb * 10 + 512) / 1024;
    snprintf(out, size, "%zu.%zu MB", tenths / 10, tenths % 10);
}

void stx_mem_title(const char *name, size_t total, const ace_heap_info_t *h, char *out, size_t size)
{
    char t[16], f[16], l[16];
    stx_mem_kb(total, t, sizeof t);
    stx_mem_kb(h->free, f, sizeof f);
    stx_mem_kb(h->largest, l, sizeof l);
    snprintf(out, size, "%s %s: %s free, largest %s", name, t, f, l);
}

static int by_psram_then_pid(const void *a, const void *b)
{
    const ace_proc_info_t *x = *(const ace_proc_info_t *const *)a, *y = *(const ace_proc_info_t *const *)b;
    if (x->mem_psram != y->mem_psram)
        return x->mem_psram > y->mem_psram ? -1 : 1;
    return x->pid - y->pid;
}

static void put_part(ace_mem_part_t *p, const char *name, size_t bytes, int kind)
{
    snprintf(p->name, sizeof p->name, "%.*s", ACE_MEM_NAME_MAX - 1, name);
    p->bytes = bytes;
    p->kind = kind;
}

int stx_mem_by_process(const ace_proc_info_t *rows, int n, const ace_mem_part_t *psram, int np,
                       ace_mem_part_t *out, int max)
{
    enum { LIMIT = 16 };
    const ace_proc_info_t *run[LIMIT];
    int count = 0;
    size_t total = 0, free_bytes = 0, held = 0;
    for (int i = 0; i < np; i++) {
        total += psram[i].bytes;
        if (psram[i].kind == ACE_MEM_FREE)
            free_bytes += psram[i].bytes;
    }
    for (int i = 0; i < n && count < LIMIT; i++)
        if (rows[i].state == ACE_PROC_RUNNING)
            run[count++] = &rows[i];
    qsort(run, count, sizeof run[0], by_psram_then_pid);

    int shown = count <= 4 ? count : 3;
    int k = 0;
    for (int i = 0; i < shown && k < max; i++) {
        bool clash = false;
        for (int j = 0; j < shown; j++)
            if (j != i && strcmp(run[i]->name, run[j]->name) == 0)
                clash = true;
        char name[32];
        if (clash)
            snprintf(name, sizeof name, "%.*s (%d)", ACE_MEM_NAME_MAX - 1 - 3 - 3, run[i]->name, run[i]->pid);
        else
            snprintf(name, sizeof name, "%s", run[i]->name);
        put_part(&out[k++], name, run[i]->mem_psram, ACE_MEM_USED);
        held += run[i]->mem_psram;
    }
    if (count > shown && k < max) {
        size_t others = 0;
        for (int i = shown; i < count; i++)
            others += run[i]->mem_psram;
        put_part(&out[k++], "Others", others, ACE_MEM_USED);
        held += others;
    }
    size_t rest = total > free_bytes + held ? total - free_bytes - held : 0;
    if (k < max)
        put_part(&out[k++], "Not programs", rest, ACE_MEM_USED);
    if (k < max)
        put_part(&out[k++], "Free", free_bytes, ACE_MEM_FREE);
    return k;
}

void stx_mem_colors(const ace_mem_part_t *parts, int n, int *colors)
{
    static const int used[] = { 8, 9, 3, 6, 12, 14 };
    int next = 0;
    for (int i = 0; i < n; i++) {
        if (parts[i].kind == ACE_MEM_FRAGMENTED) {
            colors[i] = STX_MEM_FRAGMENTED;
        } else if (parts[i].kind == ACE_MEM_FREE) {
            colors[i] = STX_MEM_FREE;
        } else {
            colors[i] = used[next < 5 ? next : 5];
            next++;
        }
    }
}

// ---- Screen saver page (task 9.29c) -------------------------------------------------------------

bool stx_saver_name_ok(const char *name)
{
    size_t n = strlen(name);
    if (n == 0 || n >= STX_SAVER_NAME_MAX || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return false;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)name[i]) && name[i] != '.' && name[i] != '_' && name[i] != '-')
            return false;
    return true;
}

static int saver_add(const char *dir, char names[][STX_SAVER_NAME_MAX], int n, int max)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return n;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < max) {
        if (!stx_saver_name_ok(e->d_name))
            continue;
        int at = 0;   // sorted insert; skip a repeat
        while (at < n && strcmp(names[at], e->d_name) < 0)
            at++;
        if (at < n && strcmp(names[at], e->d_name) == 0)
            continue;
        memmove(names[at + 1], names[at], (size_t)(n - at) * STX_SAVER_NAME_MAX);
        memcpy(names[at], e->d_name, strlen(e->d_name) + 1);   // fits: the name check bounds it
        n++;
    }
    closedir(d);
    return n;
}

int stx_saver_list(const char *dir_a, const char *dir_b, char names[][STX_SAVER_NAME_MAX], int max)
{
    int n = saver_add(dir_a, names, 0, max);
    return saver_add(dir_b, names, n, max);
}

void stx_saver_label(const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s", name);
    if (size > 0)
        out[0] = (char)toupper((unsigned char)out[0]);
}

const int stx_saver_minutes[STX_SAVER_MINUTES] = { 1, 2, 3, 5, 10, 15, 20, 30, 60 };

int stx_saver_minutes_index(const char *value)
{
    char *end;
    long v = strtol(value, &end, 10);
    if (end == value || *end != '\0')
        return -1;
    for (int i = 0; i < STX_SAVER_MINUTES; i++)
        if (stx_saver_minutes[i] == v)
            return i;
    return -1;
}

void stx_saver_custom_text(const char *value, char *out, size_t size)
{
    if (strcmp(value, "0") == 0)
        snprintf(out, size, "Custom (0 = off)");
    else
        snprintf(out, size, "Custom (%s minutes)", value);
}
