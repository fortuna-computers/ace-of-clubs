// Host tests of the Settings app's plain C (tasks 9.4f-a, 9.4f-b): settings_model.c,
// settings_theme.c, settings_text.c, and the built-in theme files.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "settings_model.h"
#include "settings_text.h"
#include "settings_theme.h"

// ---- A fake config -------------------------------------------------------------------------

static struct { char section[16], key[32], value[64]; } cfg[16];
static int cfg_n;
static char log_[512];
static int fail_on = -1;   // the Nth set/unset call (0-based) fails with ENOENT
static int calls;

static int cfg_find(const char *s, const char *k)
{
    for (int i = 0; i < cfg_n; i++)
        if (!strcmp(cfg[i].section, s) && !strcmp(cfg[i].key, k))
            return i;
    return -1;
}

static void cfg_put(const char *s, const char *k, const char *v)
{
    int i = cfg_find(s, k);
    if (i < 0) {
        i = cfg_n++;
        snprintf(cfg[i].section, sizeof cfg[i].section, "%s", s);
        snprintf(cfg[i].key, sizeof cfg[i].key, "%s", k);
    }
    snprintf(cfg[i].value, sizeof cfg[i].value, "%s", v);
}

static int f_has(const char *s, const char *k) { return cfg_find(s, k) >= 0; }

static int f_get(const char *s, const char *k, char *buf, size_t size)
{
    int i = cfg_find(s, k);
    snprintf(buf, size, "%s", i >= 0 ? cfg[i].value : "");
    return 0;
}

static int f_set(const char *s, const char *k, const char *v)
{
    if (calls++ == fail_on) {
        errno = ENOENT;
        return -1;
    }
    cfg_put(s, k, v);
    snprintf(log_ + strlen(log_), sizeof log_ - strlen(log_), "set %s.%s=%s;", s, k, v);
    return 0;
}

static int f_unset(const char *s, const char *k)
{
    if (calls++ == fail_on) {
        errno = ENOENT;
        return -1;
    }
    int i = cfg_find(s, k);
    if (i >= 0)
        cfg[i] = cfg[--cfg_n];
    snprintf(log_ + strlen(log_), sizeof log_ - strlen(log_), "unset %s.%s;", s, k);
    return 0;
}

static const sm_ops ops = { f_has, f_get, f_set, f_unset };

static sm_key keys[3] = { { .section = "wm", .key = "a" }, { .section = "wm", .key = "b" },
                          { .section = "clock", .key = "c" } };
static sm_model m;

static void fresh(void)
{
    cfg_n = 0;
    log_[0] = '\0';
    fail_on = -1;
    calls = 0;
    cfg_put("wm", "a", "1");
    cfg_put("wm", "b", "2");
    sm_init(&m, &ops, keys, 3);
    assert(sm_load(&m, NULL) == 0);
}

static void test_model(void)
{
    fresh();
    assert(!sm_dirty(&m));
    assert(strcmp(sm_get(&m, 0), "1") == 0 && sm_get(&m, 2) == NULL);
    sm_set(&m, 0, "5");
    assert(sm_dirty(&m) && sm_key_dirty(&m, 0));
    sm_set(&m, 0, "1");
    assert(!sm_dirty(&m));                       // set back: clean again
    sm_set(&m, 2, "x");
    assert(sm_key_dirty(&m, 2));                 // a key that wasn't set
    sm_set(&m, 2, NULL);
    assert(!sm_dirty(&m));

    // Apply writes only the changed keys, in order, and reports the old values.
    sm_set(&m, 2, "z");
    sm_set(&m, 0, "7");
    int failed = -1;
    assert(sm_apply(&m, &failed) == 0);
    assert(strcmp(log_, "set wm.a=7;set clock.c=z;") == 0);
    assert(m.keys[0].written && !m.keys[1].written && m.keys[2].written);
    assert(strcmp(m.keys[0].prev, "1") == 0 && m.keys[0].prev_set);
    assert(!m.keys[2].prev_set);
    assert(!sm_dirty(&m) && strcmp(sm_loaded(&m, 0), "7") == 0);

    // Unsetting a key.
    sm_set(&m, 1, NULL);
    log_[0] = '\0';
    assert(sm_apply(&m, &failed) == 0 && strcmp(log_, "unset wm.b;") == 0);
    assert(sm_loaded(&m, 1) == NULL);

    // A failing set stops at the key; the ones before stay written and loaded.
    fresh();
    sm_set(&m, 0, "8");
    sm_set(&m, 1, "9");
    fail_on = 1;
    errno = 0;
    assert(sm_apply(&m, &failed) == -1 && errno == ENOENT && failed == 1);
    assert(strcmp(sm_loaded(&m, 0), "8") == 0 && strcmp(sm_loaded(&m, 1), "2") == 0);
    assert(sm_key_dirty(&m, 1) && !sm_key_dirty(&m, 0));

    // Revert drops the edits.
    sm_revert(&m);
    assert(!sm_dirty(&m) && strcmp(sm_get(&m, 1), "2") == 0);

    // Restore unsets every key, also the unchanged ones, then reloads.
    fresh();
    assert(sm_restore(&m, NULL) == 0);
    assert(strcmp(log_, "unset wm.a;unset wm.b;unset clock.c;") == 0);
    assert(sm_get(&m, 0) == NULL && !sm_dirty(&m));
    assert(sm_find(&m, "clock", "c") == 2 && sm_find(&m, "wm", "c") == -1);
}

// ---- Themes --------------------------------------------------------------------------------

static void test_valid(void)
{
    assert(st_valid(ST_COLOR, "0") && st_valid(ST_COLOR, "15"));
    assert(!st_valid(ST_COLOR, "16") && !st_valid(ST_COLOR, "-1") && !st_valid(ST_COLOR, "x"));
    assert(!st_valid(ST_COLOR, "") && !st_valid(ST_COLOR, "none") && !st_valid(ST_COLOR, "07"));
    assert(st_valid(ST_COLOR_NONE, "none") && st_valid(ST_COLOR_NONE, "9"));
    assert(st_valid(ST_FONT, "4") && !st_valid(ST_FONT, "5"));
}

static int key_index(const char *section, const char *key)
{
    for (int i = 0; i < ST_NKEYS; i++)
        if (!strcmp(st_keys[i].section, section) && !strcmp(st_keys[i].key, key))
            return i;
    return -1;
}

static void test_parse(void)
{
    st_theme t;
    st_parse("# a theme\r\n; more\r\n\r\n[wm]\r\nbar = 7\r\nbar_text=  3  \r\n"
             "desktop = 5\r\nclock_format = %H\r\nbevel = none\r\nshadow = 16\r\nfoo = 1\r\n"
             "no equals here\r\n[ui]\r\nface = 4\r\n[other]\r\nbar = 9\r\n[wm]\r\nfont = 2",
             &t);
    assert(t.has[key_index("wm", "bar")] && !strcmp(t.val[key_index("wm", "bar")], "7"));
    assert(!strcmp(t.val[key_index("wm", "bar_text")], "3"));
    assert(!strcmp(t.val[key_index("wm", "bevel")], "none"));
    assert(!t.has[key_index("wm", "shadow")] && t.bad == 1);      // a bad value: that key only
    assert(t.ignored == 3);                                        // desktop, clock_format, foo
    assert(!strcmp(t.val[key_index("ui", "face")], "4"));
    assert(!t.has[key_index("ui", "text")]);                       // a missing key stays
    assert(!strcmp(t.val[key_index("wm", "font")], "2"));          // the last line has no \n
    assert(!t.has[key_index("wm", "menu")]);

    st_parse("", &t);
    for (int i = 0; i < ST_NKEYS; i++)
        assert(!t.has[i]);
    st_parse("bar = 3\n[ui]\nbar = 3\n", &t);                      // outside [wm]; not a [ui] key
    assert(!t.has[0] && t.ignored == 1);
}

static void test_matches(void)
{
    st_theme t;
    st_parse("[wm]\nbar = 7\nbevel = none\n", &t);
    const char *vals[ST_NKEYS] = { 0 };
    vals[key_index("wm", "bar")] = "7";
    vals[key_index("wm", "bevel")] = "none";
    assert(st_matches(&t, vals));
    vals[key_index("wm", "bar")] = "8";
    assert(!st_matches(&t, vals));
    vals[key_index("wm", "bar")] = NULL;
    assert(!st_matches(&t, vals));
    st_parse("", &t);
    assert(!st_matches(&t, vals));                                 // names nothing: matches nothing
}

static void test_names(void)
{
    char n[ST_NAME_MAX];
    assert(st_name("classic.conf", n, sizeof n) && !strcmp(n, "Classic"));
    assert(st_name("high-contrast.conf", n, sizeof n) && !strcmp(n, "High-contrast"));
    assert(!st_name("notes.txt", n, sizeof n) && !st_name(".conf", n, sizeof n));
    assert(!st_name("conf", n, sizeof n));

    st_list l = { .n = 0 };
    assert(st_list_add(&l, "/sys/etc/themes", "dark.conf"));
    assert(st_list_add(&l, "/sys/etc/themes", "classic.conf"));
    assert(!st_list_add(&l, "/sys/etc/themes", "README"));
    assert(st_list_add(&l, "/sd/etc/themes", "dark.conf"));        // replaces
    assert(st_list_add(&l, "/sd/etc/themes", "amber.conf"));
    st_list_sort(&l);
    assert(l.n == 3 && !strcmp(l.e[0].name, "Amber") && !strcmp(l.e[1].name, "Classic")
           && !strcmp(l.e[2].name, "Dark") && !strcmp(l.e[2].path, "/sd/etc/themes/dark.conf"));
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "r");
    assert(f != NULL);
    char *buf = calloc(1, 8192);
    fread(buf, 1, 8191, f);
    fclose(f);
    return buf;
}

// The value of [section] key in INI text, or NULL.
static const char *ini_get(const char *text, const char *section, const char *key, char *out)
{
    char cur[32] = "";
    while (*text) {
        char line[200];
        size_t n = strcspn(text, "\n");
        snprintf(line, sizeof line, "%.*s", (int)n, text);
        text += n + (text[n] == '\n');
        if (line[0] == '[') {
            snprintf(cur, sizeof cur, "%s", line + 1);
            cur[strcspn(cur, "]")] = '\0';
        } else if (line[0] != '#' && strcmp(cur, section) == 0) {
            char k[40], v[100];
            if (sscanf(line, "%39[^ =] = %99[^\n]", k, v) == 2 && !strcmp(k, key)) {
                snprintf(out, 100, "%s", v);
                return out;
            }
        }
    }
    return NULL;
}

static void test_builtin_themes(void)
{
    char *system = slurp("../programs/etc/system.conf");
    char *classic = slurp("../programs/etc/themes/classic.conf");
    st_theme t;
    st_parse(classic, &t);
    assert(t.bad == 0 && t.ignored == 0);
    for (int i = 0; i < ST_NKEYS; i++) {
        char buf[100];
        assert(t.has[i]);                                          // every key the page owns
        const char *def = ini_get(system, st_keys[i].section, st_keys[i].key, buf);
        assert(def != NULL && !strcmp(def, t.val[i]));             // and the same as the default
    }
    free(system);
    free(classic);
    const char *others[] = { "dark", "high-contrast" };
    for (int k = 0; k < 2; k++) {
        char path[80];
        snprintf(path, sizeof path, "../programs/etc/themes/%s.conf", others[k]);
        char *text = slurp(path);
        st_parse(text, &t);
        assert(t.bad == 0 && t.ignored == 0);
        for (int i = 0; i < ST_NKEYS; i++)
            assert(t.has[i]);
        free(text);
    }
}

// ---- Text helpers --------------------------------------------------------------------------

static void test_offsets(void)
{
    int m_;
    assert(stx_offset_parse("+00:00", &m_) && m_ == 0);
    assert(stx_offset_parse("-03:00", &m_) && m_ == -180);
    assert(stx_offset_parse("+05:45", &m_) && m_ == 345);
    assert(stx_offset_parse("+14:00", &m_) && m_ == 840);
    assert(stx_offset_parse("-12:00", &m_) && m_ == -720);
    const char *bad[] = { "+14:30", "-12:30", "3:00", "+3:00", "+03:60", "", "+03:0a", "03:00:00",
                          "+0300" };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++)
        assert(!stx_offset_parse(bad[i], &m_));
    char buf[8];
    stx_offset_format(-570, buf, sizeof buf);
    assert(!strcmp(buf, "-09:30"));
    stx_offset_format(345, buf, sizeof buf);
    assert(!strcmp(buf, "+05:45"));
    stx_offset_format(0, buf, sizeof buf);
    assert(!strcmp(buf, "+00:00"));
    // The list: ascending, every entry parses back, -12:00 first and +14:00 last.
    assert(stx_offset_count == 38 && stx_offsets[0] == -720 && stx_offsets[37] == 840);
    for (int i = 0; i < stx_offset_count; i++) {
        stx_offset_format(stx_offsets[i], buf, sizeof buf);
        assert(stx_offset_parse(buf, &m_) && m_ == stx_offsets[i]);
        assert(i == 0 || stx_offsets[i] > stx_offsets[i - 1]);
    }
    assert(stx_offset_index(-180) >= 0 && stx_offset_index(-181) == -1);
    assert(stx_offsets[stx_offset_index(525)] == 525);              // +08:45
}

static void test_fields(void)
{
    int a, b, c;
    assert(stx_parse_date("2026-12-08", &a, &b, &c) && a == 2026 && b == 12 && c == 8);
    assert(stx_parse_date("  2026-12-08  ", &a, &b, &c));
    assert(stx_parse_date("2028-02-29", &a, &b, &c));
    assert(!stx_parse_date("2027-02-29", &a, &b, &c));
    const char *bad_d[] = { "2026-02-30", "2026-13-01", "1999-12-31", "2100-01-01", "2026-1-01",
                            "2026/12/08", "", "2026-12-08x", "2026-00-10", "2026-12-00" };
    for (unsigned i = 0; i < sizeof bad_d / sizeof bad_d[0]; i++)
        assert(!stx_parse_date(bad_d[i], &a, &b, &c));
    assert(stx_parse_time("23:59:59", &a, &b, &c) && a == 23 && b == 59 && c == 59);
    assert(stx_parse_time(" 00:00:00 ", &a, &b, &c));
    const char *bad_t[] = { "24:00:00", "12:60:00", "12:00", "12:00:60", "1:00:00", "" };
    for (unsigned i = 0; i < sizeof bad_t / sizeof bad_t[0]; i++)
        assert(!stx_parse_time(bad_t[i], &a, &b, &c));
}

static void test_names_text(void)
{
    assert(stx_hostname_ok("ace-of-clubs") && stx_hostname_ok("a"));
    assert(!stx_hostname_ok("") && !stx_hostname_ok("-a") && !stx_hostname_ok("a-")
           && !stx_hostname_ok("a b") && !stx_hostname_ok("a_b"));
    char long33[40], long32[40];
    memset(long33, 'a', 33);
    long33[33] = '\0';
    memset(long32, 'a', 32);
    long32[32] = '\0';
    assert(!stx_hostname_ok(long33) && stx_hostname_ok(long32));
    assert(stx_server_ok("pool.ntp.org") && !stx_server_ok("") && !stx_server_ok("a b"));
    assert(stx_clock_kind_of("%H:%M") == STX_CLOCK_24);
    assert(stx_clock_kind_of("%I:%M %p") == STX_CLOCK_12);
    assert(stx_clock_kind_of("%H:%M:%S") == STX_CLOCK_CUSTOM);
}

static void test_sizes(void)
{
    char b[24];
    stx_size(0, b, sizeof b);
    assert(!strcmp(b, "0 B"));
    stx_size(1023, b, sizeof b);
    assert(!strcmp(b, "1023 B"));
    stx_size(1024, b, sizeof b);
    assert(!strcmp(b, "1 KB"));
    stx_size(512 * 1024, b, sizeof b);
    assert(!strcmp(b, "512 KB"));
    stx_size(1572864, b, sizeof b);
    assert(!strcmp(b, "1.5 MB"));
    stx_size((uint64_t)(29.7 * 1024 * 1024 * 1024), b, sizeof b);
    assert(!strcmp(b, "29.7 GB"));

    ace_mount_t sd = { .path = "/sd", .slot = 1, .type = "FAT32",
                       .size = (uint64_t)(29.7 * 1024 * 1024 * 1024),
                       .free = (uint64_t)(12.1 * 1024 * 1024 * 1024) };
    char row[64];
    stx_storage_row(&sd, row, sizeof row);
    assert(!strcmp(row, "/sd  FAT32  29.7 GB, 12.1 GB free"));
    ace_mount_t sys = { .path = "/sys", .slot = -1, .type = "ROM", .size = 1572864, .read_only = true };
    stx_storage_row(&sys, row, sizeof row);
    assert(!strcmp(row, "/sys  ROM  1.5 MB, read-only"));
}

static void test_ntp_text(void)
{
    ace_ntp_status_t st = { .state = ACE_NTP_OFF };
    char s[64];
    setenv("TZ", "UTC0", 1);   // last_sync is UTC, shown in the zone
    stx_ntp_text(&st, s, sizeof s);
    assert(!strcmp(s, "NTP is off"));
    st.state = ACE_NTP_NO_OFFSET;
    stx_ntp_text(&st, s, sizeof s);
    assert(!strcmp(s, "Set the UTC offset first"));
    st.state = ACE_NTP_WAITING;
    snprintf(st.server, sizeof st.server, "pool.ntp.org");
    stx_ntp_text(&st, s, sizeof s);
    assert(!strcmp(s, "Waiting for pool.ntp.org"));
    st.state = ACE_NTP_SYNCED;
    st.last_sync = 1796731201;                                     // 2026-12-08 12:00:01
    stx_ntp_text(&st, s, sizeof s);
    assert(!strcmp(s, "Synced 2026-12-08 12:00:01"));
}

static ace_proc_info_t proc(int pid, const char *name, int state, size_t psram, size_t fast, int threads)
{
    ace_proc_info_t p = { .pid = pid, .state = state, .mem_psram = psram, .mem_fast = fast,
                          .threads = threads };
    snprintf(p.name, sizeof p.name, "%s", name);
    return p;
}

static void test_processes_text(void)
{
    char s[128];
    ace_heap_info_t h = { .total = 320 * 1024, .free = 120 * 1024, .largest = 96 * 1024 };
    stx_heap_text(&h, s, sizeof s);
    assert(!strcmp(s, "120 KB free, largest 96 KB"));
    h = (ace_heap_info_t){ .total = 8 * 1024 * 1024, .free = 0, .largest = 0 };
    stx_heap_text(&h, s, sizeof s);
    assert(!strcmp(s, "0 B free, largest 0 B"));
    h.free = h.largest = h.total;
    stx_heap_text(&h, s, sizeof s);
    assert(!strcmp(s, "8 MB free, largest 8 MB"));

    // Rows: all the same width, and the same as the header.
    stx_proc_header(s, sizeof s);
    size_t width = strlen(s);
    assert(width == STX_PROC_ROW_WIDTH);
    ace_proc_info_t rows[] = {
        proc(1, "init", ACE_PROC_RUNNING, 0, 0, 0),
        proc(9999, "abcdefghijklmno", ACE_PROC_RUNNING, 8 * 1024 * 1024 - 100000, 1047040, 12),
        proc(12, "x", ACE_PROC_EXITED, 7, 64 * 1024, 1),
        proc(13, "term", ACE_PROC_KILLED, 1500000, 100, 0),
        proc(14, "odd", 77, 1023, 1024, 3),
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        stx_proc_row(&rows[i], s, sizeof s);
        assert(strlen(s) == width);
    }
    stx_proc_row(&rows[0], s, sizeof s);
    assert(!strcmp(s, "   1 init               0B    0B  0 run   "));
    stx_proc_row(&rows[1], s, sizeof s);
    assert(strstr(s, "9999 abcdefghijklmno  7.9M 1022K 12 run") != NULL);
    stx_proc_row(&rows[2], s, sizeof s);
    assert(strstr(s, "exited") != NULL && strstr(s, "7B") != NULL && strstr(s, "64K") != NULL);
    stx_proc_row(&rows[3], s, sizeof s);
    assert(strstr(s, "killed") != NULL && strstr(s, "1.4M") != NULL);
    stx_proc_row(&rows[4], s, sizeof s);
    assert(strstr(s, " ?     ") != NULL);

    assert(!stx_proc_killable(&rows[0]));
    ace_proc_info_t five = proc(5, "sh", ACE_PROC_RUNNING, 0, 0, 1);
    assert(stx_proc_killable(&five));
    five.state = ACE_PROC_EXITED;
    assert(!stx_proc_killable(&five));
    five.state = ACE_PROC_KILLED;
    assert(!stx_proc_killable(&five));

    ace_proc_info_t term = proc(12, "term", ACE_PROC_RUNNING, 0, 0, 1);
    stx_kill_question(&term, 5, s, sizeof s);
    assert(!strcmp(s, "End process 12 (term)? Its unsaved work is lost."));
    ace_proc_info_t wm = proc(3, "wm", ACE_PROC_RUNNING, 0, 0, 1);
    stx_kill_question(&wm, 5, s, sizeof s);
    assert(!strcmp(s, "End process 3 (wm)? Its unsaved work is lost. Every window closes, this one too."));
    ace_proc_info_t me = proc(5, "settings", ACE_PROC_RUNNING, 0, 0, 1);
    stx_kill_question(&me, 5, s, sizeof s);
    assert(!strcmp(s, "End process 5 (settings)? Its unsaved work is lost. This closes Settings."));
    me = proc(5, "wm", ACE_PROC_RUNNING, 0, 0, 1);
    stx_kill_question(&me, 5, s, sizeof s);
    assert(strstr(s, "this one too.") != NULL && strstr(s, "This closes Settings.") != NULL);
    for (size_t size = 1; size < 90; size++) {   // cut cleanly, never past size
        char small[128];
        memset(small, 'Z', sizeof small);
        stx_kill_question(&me, 5, small, size);
        assert(strlen(small) < size && small[size] == 'Z');
    }
}

static void test_empty_model(void)
{
    sm_model m = { .ops = &ops, .keys = NULL, .n = 0 };
    int failed = -1;
    assert(sm_load(&m, &failed) == 0);
    assert(!sm_dirty(&m));
    assert(sm_apply(&m, &failed) == 0);
    assert(sm_restore(&m, &failed) == 0);
    sm_revert(&m);
    assert(failed == -1);
}

static void test_services_text(void)
{
    char s[128];
    service_info a = { .name = "telnetd", .state = SERVICE_RUNNING, .pid = 12 };
    service_info b = { .name = "abcdefghijklmno", .state = SERVICE_WAITING, .pid = 0 };
    stx_service_header(s, sizeof s);
    size_t width = strlen(s);
    assert(width <= STX_PROC_ROW_WIDTH);
    stx_service_row(&a, true, s, sizeof s);
    assert(!strcmp(s, "telnetd         running     12 yes"));
    stx_service_row(&b, false, s, sizeof s);
    assert(!strcmp(s, "abcdefghijklmno waiting        "));
    for (int st = SERVICE_STOPPED; st <= SERVICE_FAILED; st++) {
        b.state = st;
        b.pid = 99999;
        stx_service_row(&b, true, s, sizeof s);
        assert(strlen(s) <= STX_PROC_ROW_WIDTH);
    }

    assert(stx_word_has("a bb ccc", "a") && stx_word_has("a bb ccc", "bb") && stx_word_has("a bb ccc", "ccc"));
    assert(!stx_word_has("a bb ccc", "b") && !stx_word_has("telnetd", "tel") && !stx_word_has("tel", "telnetd"));
    assert(!stx_word_has("", "a") && stx_word_has("  a   bb ", "bb"));

    stx_word_set("", "a", true, s, sizeof s);
    assert(!strcmp(s, "a"));
    stx_word_set("a", "b", true, s, sizeof s);
    assert(!strcmp(s, "a b"));
    stx_word_set("a b", "b", true, s, sizeof s);
    assert(!strcmp(s, "a b"));
    stx_word_set("a b c", "a", false, s, sizeof s);
    assert(!strcmp(s, "b c"));
    stx_word_set("a b c", "b", false, s, sizeof s);
    assert(!strcmp(s, "a c"));
    stx_word_set("a b c", "c", false, s, sizeof s);
    assert(!strcmp(s, "a b"));
    stx_word_set("a b", "z", false, s, sizeof s);
    assert(!strcmp(s, "a b"));
    stx_word_set("  a   b ", "c", true, s, sizeof s);
    assert(!strcmp(s, "a b c"));
    stx_word_set("a", "a", false, s, sizeof s);
    assert(!strcmp(s, ""));

    stx_service_error("start", "telnetd", ECONNREFUSED, s, sizeof s);
    assert(!strcmp(s, "Can't start telnetd: init is not answering."));
    stx_service_error("stop", "x", ETIMEDOUT, s, sizeof s);
    assert(strstr(s, "did not reply") != NULL);
    stx_service_error("stop", "x", ENOENT, s, sizeof s);
    assert(strstr(s, "no such service") != NULL);
    stx_service_error("start", "x", EALREADY, s, sizeof s);
    assert(strstr(s, "already running") != NULL);
    stx_service_error("start", "x", EACCES, s, sizeof s);
    assert(strstr(s, strerror(EACCES)) != NULL);
}

static void test_ramdisk_text(void)
{
    for (int i = 0; i < STX_TMP_SIZES; i++)
        assert(stx_tmp_size_index(stx_tmp_sizes[i]) == i);
    assert(stx_tmp_size_index("1536K") == -1);
    assert(stx_tmp_size_index("1m") == -1);
    assert(stx_tmp_size_index("") == -1);
    assert(stx_tmp_size_index("0") == -1);

    const char *good[] = { "64K", "4M", "65536", "1536K" };
    const char *bad[] = { "32K", "5M", "4097K", "abc", "", "1G" };
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++)
        assert(stx_tmp_size_ok(good[i]));
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        assert(!stx_tmp_size_ok(bad[i]));

    ace_mount_t m[3];
    memset(m, 0, sizeof m);
    strcpy(m[0].path, "/sys");
    strcpy(m[1].path, "/sd");
    strcpy(m[2].path, "/tmp");
    m[2].size = 1048576;
    m[2].free = 1027072;
    char s[64];
    stx_tmp_status(m, 3, s, sizeof s);
    assert(!strcmp(s, "/tmp: 1024 KB, 1003 KB free"));
    stx_tmp_status(m, 2, s, sizeof s);
    assert(!strcmp(s, "No RAM drive"));
    stx_tmp_status(m, 0, s, sizeof s);
    assert(!strcmp(s, "No RAM drive"));
}


// ---- Memory page (9.28b) ---------------------------------------------------------------------



static void test_memory_text(void)
{
    char s[64];
    stx_mem_kb(0, s, sizeof s);
    assert(!strcmp(s, "0 KB"));
    stx_mem_kb(511, s, sizeof s);
    assert(!strcmp(s, "0 KB"));   // (511 + 512) / 1024 = 0
    stx_mem_kb(1023, s, sizeof s);
    assert(!strcmp(s, "1 KB"));
    stx_mem_kb(512, s, sizeof s);
    assert(!strcmp(s, "1 KB"));
    stx_mem_kb(9999 * 1024, s, sizeof s);
    assert(!strcmp(s, "9999 KB"));
    stx_mem_kb(10000 * 1024, s, sizeof s);
    assert(!strcmp(s, "9.8 MB"));
    stx_mem_kb(12595 * 1024, s, sizeof s);
    assert(!strcmp(s, "12.3 MB"));

    ace_heap_info_t h = { .total = 512 * 1024, .free = 120 * 1024, .largest = 96 * 1024 };
    char t[96];
    stx_mem_title("SRAM", 512 * 1024, &h, t, sizeof t);
    assert(!strcmp(t, "SRAM 512 KB: 120 KB free, largest 96 KB"));

    // Colors: used parts take 8, 9, 3 ... in order, whatever lies between.
    ace_mem_part_t parts[4] = { { "A", 1, ACE_MEM_USED }, { "F", 1, ACE_MEM_FREE },
                                { "B", 1, ACE_MEM_USED }, { "G", 1, ACE_MEM_FRAGMENTED } };
    int col[4];
    stx_mem_colors(parts, 4, col);
    assert(col[0] == 8 && col[1] == STX_MEM_FREE && col[2] == 9 && col[3] == STX_MEM_FRAGMENTED);
    ace_mem_part_t seven[7];
    int c7[7];
    for (int i = 0; i < 7; i++)
        seven[i] = (ace_mem_part_t){ "x", 1, ACE_MEM_USED };
    stx_mem_colors(seven, 7, c7);
    assert(c7[0] == 8 && c7[1] == 9 && c7[2] == 3 && c7[3] == 6 && c7[4] == 12 && c7[5] == 14 && c7[6] == 14);
}

static void test_by_process(void)
{
    ace_mem_part_t ps[3] = { { "Programs", 3000, ACE_MEM_USED }, { "Kernel", 1000, ACE_MEM_USED },
                             { "Free", 6000, ACE_MEM_FREE } };
    ace_mem_part_t out[ACE_MEM_PARTS_MAX];
    // No process: Not programs + Free.
    int n = stx_mem_by_process(NULL, 0, ps, 3, out, ACE_MEM_PARTS_MAX);
    assert(n == 2 && !strcmp(out[0].name, "Not programs") && out[0].bytes == 4000);
    assert(!strcmp(out[1].name, "Free") && out[1].bytes == 6000 && out[1].kind == ACE_MEM_FREE);

    // Four: all by name, sorted by size, ties by pid; an ended row is skipped.
    ace_proc_info_t r[6] = { proc(5, "d", 0, 100, 0, 0), proc(2, "b", 0, 500, 0, 0), proc(3, "c", 0, 500, 0, 0),
                             proc(1, "a", 0, 900, 0, 0), proc(9, "gone", ACE_PROC_EXITED, 5000, 0, 0) };
    n = stx_mem_by_process(r, 5, ps, 3, out, ACE_MEM_PARTS_MAX);
    assert(n == 6);
    assert(!strcmp(out[0].name, "a") && !strcmp(out[1].name, "b") && !strcmp(out[2].name, "c")
           && !strcmp(out[3].name, "d"));
    assert(!strcmp(out[4].name, "Not programs") && out[4].bytes == 4000 - 2000);

    // Five: the 3 biggest and Others (the two smallest).
    r[4] = proc(6, "e", 0, 50, 0, 0);
    n = stx_mem_by_process(r, 5, ps, 3, out, ACE_MEM_PARTS_MAX);
    assert(n == 6 && !strcmp(out[3].name, "Others") && out[3].bytes == 150);

    // A clash among the shown ones names both; one with an Others row does not.
    ace_proc_info_t c[5] = { proc(1, "term", 0, 900, 0, 0), proc(2, "term", 0, 800, 0, 0), proc(3, "x", 0, 700, 0, 0),
                             proc(4, "y", 0, 10, 0, 0), proc(5, "x", 0, 5, 0, 0) };
    n = stx_mem_by_process(c, 5, ps, 3, out, ACE_MEM_PARTS_MAX);
    assert(!strcmp(out[0].name, "term (1)") && !strcmp(out[1].name, "term (2)"));
    assert(!strcmp(out[2].name, "x") && !strcmp(out[3].name, "Others"));

    // Past total - free: Not programs is 0.
    ace_proc_info_t big[1] = { proc(1, "huge", 0, 9000, 0, 0) };
    n = stx_mem_by_process(big, 1, ps, 3, out, ACE_MEM_PARTS_MAX);
    assert(n == 3 && out[1].bytes == 0);
}

static void test_saver_text(void)
{
    assert(stx_saver_name_ok("starfield") && stx_saver_name_ok("a.b_c-1"));
    assert(!stx_saver_name_ok("") && !stx_saver_name_ok(".") && !stx_saver_name_ok(".."));
    assert(!stx_saver_name_ok("a/b") && !stx_saver_name_ok("a b"));
    char big[40];
    memset(big, 'a', 32);
    big[32] = '\0';
    assert(!stx_saver_name_ok(big));

    char label[16];
    stx_saver_label("starfield", label, sizeof label);
    assert(!strcmp(label, "Starfield"));
    stx_saver_label("Maze", label, sizeof label);
    assert(!strcmp(label, "Maze"));
    stx_saver_label("x", label, 1);   // truncated to nothing, not a crash
    assert(label[0] == '\0');

    // Two folders merged, sorted, no repeats, unfit names left out, a missing folder empty.
    char da[] = "/tmp/stx_saver_a_XXXXXX", db[] = "/tmp/stx_saver_b_XXXXXX";
    assert(mkdtemp(da) != NULL && mkdtemp(db) != NULL);
    const char *in_a[] = { "starfield", "maze", "bad name" }, *in_b[] = { "maze", "aurora" };
    char path[96];
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", da, in_a[i]);
        fclose(fopen(path, "w"));
    }
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", db, in_b[i]);
        fclose(fopen(path, "w"));
    }
    char names[STX_SAVERS_MAX][STX_SAVER_NAME_MAX];
    int n = stx_saver_list(da, db, names, STX_SAVERS_MAX);
    assert(n == 3 && !strcmp(names[0], "aurora") && !strcmp(names[1], "maze") &&
           !strcmp(names[2], "starfield"));
    n = stx_saver_list("/tmp/stx_saver_missing", db, names, STX_SAVERS_MAX);
    assert(n == 2 && !strcmp(names[0], "aurora") && !strcmp(names[1], "maze"));
    assert(stx_saver_list(da, db, names, 2) == 2);   // the cap
    assert(stx_saver_list("/tmp/stx_saver_missing", "/tmp/stx_saver_missing2", names, 4) == 0);
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", da, in_a[i]);
        remove(path);
    }
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", db, in_b[i]);
        remove(path);
    }
    rmdir(da);
    rmdir(db);

    assert(stx_saver_minutes_index("1") == 0 && stx_saver_minutes_index("10") == 4);
    assert(stx_saver_minutes_index("60") == STX_SAVER_MINUTES - 1);
    assert(stx_saver_minutes_index("7") == -1 && stx_saver_minutes_index("0") == -1);
    assert(stx_saver_minutes_index("") == -1 && stx_saver_minutes_index("10x") == -1);
    char t[32];
    stx_saver_custom_text("7", t, sizeof t);
    assert(!strcmp(t, "Custom (7 minutes)"));
    stx_saver_custom_text("0", t, sizeof t);
    assert(!strcmp(t, "Custom (0 = off)"));
}

int main(void)
{
    test_model();
    test_valid();
    test_parse();
    test_matches();
    test_names();
    test_builtin_themes();
    test_offsets();
    test_fields();
    test_names_text();
    test_sizes();
    test_ntp_text();
    test_processes_text();
    test_empty_model();
    test_services_text();
    test_ramdisk_text();
    test_memory_text();
    test_by_process();
    test_saver_text();
    puts("test_settings: ok");
    return 0;
}
