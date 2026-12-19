// ace: the system's own calls (<ace.h>, <ace/*.h>) for Lua: processes,
// mounts and the SD card, the terminal, the graphics card, kshell, reboot and halt, the
// settings (config_*), Wi-Fi (wifi_*), NTP (ntp_*), audio and I2C. Raw
// sector access (ace_sd_read/write) is left out on purpose. Errors come back
// as nil, message, errno, as in io.open. The standard calls are in `posix`.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ace.h>
#include <ace/audio.h>
#include <ace/config.h>
#include <ace/fs.h>
#include <ace/gpu.h>
#include <ace/i2c.h>
#include <ace/mem.h>
#include <ace/ntp.h>
#include <ace/path.h>
#include <ace/proc.h>
#include <ace/sd.h>
#include <ace/sys.h>
#include <ace/tty.h>
#include <ace/wifi.h>

#include "lauxlib.h"
#include "lua.h"

#define PROC_MAX 16    // ace_proc_list: at most 16 at once
#define MOUNT_MAX 8
#define PATH_MAX_ACE 256

static int fail(lua_State *L, const char *what)
{
    int err = errno;
    lua_pushnil(L);
    lua_pushfstring(L, "%s: %s", what, strerror(err));
    lua_pushinteger(L, err);
    return 3;
}

static int result(lua_State *L, int r, const char *what)
{
    if (r == -1)
        return fail(L, what);
    lua_pushboolean(L, 1);
    return 1;
}

static void set_int(lua_State *L, const char *key, lua_Integer v)
{
    lua_pushinteger(L, v);
    lua_setfield(L, -2, key);
}

static void set_str(lua_State *L, const char *key, const char *v)
{
    lua_pushstring(L, v);
    lua_setfield(L, -2, key);
}

// --- processes

static const char *const proc_states[] = { "running", "exited", "killed" };

// ps(): a list of { pid, parent, pgid, name, state, exit_code, mem_psram,
// mem_fast, threads }; state is "running", "exited" or "killed".
static int l_ps(lua_State *L)
{
    ace_proc_info_t procs[PROC_MAX];
    int n = ace_proc_list(procs, PROC_MAX);
    if (n == -1)
        return fail(L, "ps");
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        const ace_proc_info_t *p = &procs[i];
        lua_createtable(L, 0, 8);
        set_int(L, "pid", p->pid);
        set_int(L, "parent", p->parent);
        set_int(L, "pgid", p->pgid);
        set_str(L, "name", p->name);
        bool known = p->state >= 0 && p->state < (int)(sizeof proc_states / sizeof proc_states[0]);
        set_str(L, "state", known ? proc_states[p->state] : "unknown");
        set_int(L, "exit_code", p->exit_code);
        set_int(L, "mem_psram", (lua_Integer)p->mem_psram);
        set_int(L, "mem_fast", (lua_Integer)p->mem_fast);
        set_int(L, "threads", p->threads);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

// mem_info(): { internal = {total, free, largest, min_free}, psram = {...} },
// in bytes.
static void push_heap(lua_State *L, const char *key, const ace_heap_info_t *h)
{
    lua_createtable(L, 0, 4);
    set_int(L, "total", (lua_Integer)h->total);
    set_int(L, "free", (lua_Integer)h->free);
    set_int(L, "largest", (lua_Integer)h->largest);
    set_int(L, "min_free", (lua_Integer)h->min_free);
    lua_setfield(L, -2, key);
}

static int l_mem_info(lua_State *L)
{
    ace_mem_info_t m;
    if (ace_mem_info(&m) == -1)
        return fail(L, "mem_info");
    lua_createtable(L, 0, 2);
    push_heap(L, "internal", &m.internal);
    push_heap(L, "psram", &m.psram);
    return 1;
}

// mem_parts("sram"|"psram"|"flash"): an array of { name, bytes, kind =
// "used"|"fragmented"|"free" }, in the kernel's pile order.
static int l_mem_parts(lua_State *L)
{
    static const char *const memories[] = { "sram", "psram", "flash", NULL };
    static const int ids[] = { ACE_MEM_SRAM, ACE_MEM_PSRAM, ACE_MEM_FLASH };
    static const char *const kinds[] = { "used", "fragmented", "free" };
    int memory = ids[luaL_checkoption(L, 1, NULL, memories)];
    ace_mem_part_t parts[ACE_MEM_PARTS_MAX];
    int n = ace_mem_parts(memory, parts, ACE_MEM_PARTS_MAX);
    if (n == -1)
        return fail(L, "mem_parts");
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        bool known = parts[i].kind >= 0 && parts[i].kind < 3;
        lua_createtable(L, 0, 3);
        set_str(L, "name", parts[i].name);
        set_int(L, "bytes", (lua_Integer)parts[i].bytes);
        set_str(L, "kind", known ? kinds[parts[i].kind] : "unknown");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

// cpu_times(): { busy = {c0, c1}, total = {c0, c1} } in microseconds since
// boot. temperature(): degrees Celsius (41.5).
static int l_cpu_times(lua_State *L)
{
    ace_cpu_times_t t;
    if (ace_cpu_times(&t) == -1)
        return fail(L, "cpu_times");
    lua_createtable(L, 0, 2);
    for (int field = 0; field < 2; field++) {
        const uint64_t *v = field == 0 ? t.busy_us : t.total_us;
        lua_createtable(L, ACE_CPU_CORES, 0);
        for (int c = 0; c < ACE_CPU_CORES; c++) {
            lua_pushinteger(L, (lua_Integer)v[c]);
            lua_rawseti(L, -2, c + 1);
        }
        lua_setfield(L, -2, field == 0 ? "busy" : "total");
    }
    return 1;
}

static int l_temperature(lua_State *L)
{
    int tenths;
    if (ace_temperature(&tenths) == -1)
        return fail(L, "temperature");
    lua_pushnumber(L, tenths / 10.0);
    return 1;
}

static int l_kshell(lua_State *L)
{
    (void)L;
    ace_kshell();
    return 0;
}

// reboot(), halt(): the clean shutdown; they return only on an error
// (nil, message, errno).
static int l_reboot(lua_State *L)
{
    return result(L, ace_reboot(), "reboot");
}

static int l_halt(lua_State *L)
{
    return result(L, ace_halt(), "halt");
}

// --- terminal and graphics card

// tty_is_shown([fd]): whether the terminal on fd (1 default) is on the
// screen. Takes an integer; for a posix.fd use f:fileno().
static int l_tty_is_shown(lua_State *L)
{
    int r = ace_tty_is_shown((int)luaL_optinteger(L, 1, 1));
    if (r == -1)
        return fail(L, "tty_is_shown");
    lua_pushboolean(L, r);
    return 1;
}

static int l_gpu_terminal_mode(lua_State *L)
{
    return result(L, ace_gpu_terminal_mode(), "gpu_terminal_mode");
}

// --- file systems and the SD card

// mounts(): a list of { path, slot, type, size, free, read_only }.
static int l_mounts(lua_State *L)
{
    ace_mount_t mounts[MOUNT_MAX];
    int n = ace_fs_mounts(mounts, MOUNT_MAX);
    if (n == -1)
        return fail(L, "mounts");
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        const ace_mount_t *m = &mounts[i];
        lua_createtable(L, 0, 6);
        set_str(L, "path", m->path);
        set_int(L, "slot", m->slot);
        set_str(L, "type", m->type);
        set_int(L, "size", (lua_Integer)m->size);
        set_int(L, "free", (lua_Integer)m->free);
        lua_pushboolean(L, m->read_only);
        lua_setfield(L, -2, "read_only");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

static int l_mount(lua_State *L)
{
    return result(L, ace_fs_mount(), "mount");
}

// eject([force]): unmount the card; force closes files still open on it.
static int l_eject(lua_State *L)
{
    return result(L, ace_fs_eject(lua_toboolean(L, 1)), "eject");
}

static int l_open_files(lua_State *L)
{
    int n = ace_fs_open_files();
    if (n == -1)
        return fail(L, "open_files");
    lua_pushinteger(L, n);
    return 1;
}

static int l_format(lua_State *L)
{
    return result(L, ace_fs_format(), "format");
}

// partitions(): a list of { slot, type, start, count, skip }; skip is nil
// for a FAT partition that mounts, else why it doesn't.
static int l_partitions(lua_State *L)
{
    ace_partition_t parts[ACE_PARTITION_MAX];
    int n = ace_fs_partitions(parts, ACE_PARTITION_MAX);
    if (n == -1)
        return fail(L, "partitions");
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        const ace_partition_t *p = &parts[i];
        lua_createtable(L, 0, 5);
        set_int(L, "slot", p->slot);
        set_int(L, "type", p->type);
        set_int(L, "start", p->start);
        set_int(L, "count", p->count);
        if (p->skip[0] != '\0')
            set_str(L, "skip", p->skip);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

static int l_sd_present(lua_State *L)
{
    lua_pushboolean(L, ace_sd_present());
    return 1;
}

// sd_info(): { type, sectors, size, freq_khz, manufacturer, oem, name,
// revision, serial, year, month }.
static int l_sd_info(lua_State *L)
{
    ace_sd_info_t info;
    if (ace_sd_info(&info) == -1)
        return fail(L, "sd_info");
    lua_createtable(L, 0, 11);
    set_str(L, "type", info.type);
    set_int(L, "sectors", info.sector_count);
    set_int(L, "size", (lua_Integer)info.sector_count * ACE_SD_SECTOR_SIZE);
    set_int(L, "freq_khz", info.freq_khz);
    set_int(L, "manufacturer", info.manufacturer);
    set_str(L, "oem", info.oem);
    set_str(L, "name", info.name);
    set_int(L, "revision", info.revision);
    set_int(L, "serial", info.serial);
    set_int(L, "year", info.year);
    set_int(L, "month", info.month);
    return 1;
}

// --- settings (<ace/config.h>)

// config_has(section, key): true or false.
static int l_config_has(lua_State *L)
{
    int has = ace_config_has(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    if (has == -1)
        return fail(L, "config_has");
    lua_pushboolean(L, has);
    return 1;
}

// config_get(section, key [, default]): the value; default (or nil) when
// the key isn't set.
static int l_config_get(lua_State *L)
{
    const char *section = luaL_checkstring(L, 1);
    const char *key = luaL_checkstring(L, 2);
    const char *dflt = luaL_optstring(L, 3, NULL);
    if (dflt == NULL) {
        int has = ace_config_has(section, key);
        if (has == -1)
            return fail(L, "config_get");
        if (has == 0) {
            lua_pushnil(L);
            return 1;
        }
    }
    char value[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get(section, key, dflt, value, sizeof value) == -1)
        return fail(L, "config_get");
    lua_pushstring(L, value);
    return 1;
}

static int l_config_set(lua_State *L)
{
    return result(L, ace_config_set(luaL_checkstring(L, 1), luaL_checkstring(L, 2),
                                    luaL_checkstring(L, 3)), "config_set");
}

static int l_config_unset(lua_State *L)
{
    return result(L, ace_config_unset(luaL_checkstring(L, 1), luaL_checkstring(L, 2)),
                  "config_unset");
}

// config_entries(): a list of { section, key, value, from_sd }, built-in
// keys first.
static int l_config_entries(lua_State *L)
{
    ace_config_entry_t e;
    lua_newtable(L);
    int i;
    for (i = 0; ace_config_entry(i, &e) == 0; i++) {
        lua_createtable(L, 0, 4);
        set_str(L, "section", e.section);
        set_str(L, "key", e.key);
        set_str(L, "value", e.value);
        lua_pushboolean(L, e.from_sd);
        lua_setfield(L, -2, "from_sd");
        lua_rawseti(L, -2, i + 1);
    }
    if (errno != ENOENT)
        return fail(L, "config_entries");
    return 1;
}

// --- paths

// --- Wi-Fi (<ace/wifi.h>)

static const char *const wifi_states[] = { "off", "idle", "connecting", "connected" };

// An address in network byte order as "a.b.c.d"; nothing when it is 0.
static void set_ip(lua_State *L, const char *key, uint32_t ip)
{
    if (ip == 0)
        return;
    const uint8_t *b = (const uint8_t *)&ip;
    lua_pushfstring(L, "%d.%d.%d.%d", b[0], b[1], b[2], b[3]);
    lua_setfield(L, -2, key);
}

// wifi_connect(ssid [, password]): true; starts connecting, see wifi_status.
static int l_wifi_connect(lua_State *L)
{
    const char *ssid = luaL_checkstring(L, 1);
    const char *password = luaL_optstring(L, 2, NULL);
    return result(L, ace_wifi_connect(ssid, password), "wifi_connect");
}

static int l_wifi_on(lua_State *L)
{
    return result(L, ace_wifi_on(), "wifi_on");
}

static int l_wifi_off(lua_State *L)
{
    return result(L, ace_wifi_off(), "wifi_off");
}

static int l_wifi_forget(lua_State *L)
{
    return result(L, ace_wifi_forget(), "wifi_forget");
}

// wifi_scan(): a list of { ssid, rssi, channel, secured }, strongest first.
static int l_wifi_scan(lua_State *L)
{
    ace_wifi_ap_t aps[ACE_WIFI_SCAN_MAX];
    int n = ace_wifi_scan(aps, ACE_WIFI_SCAN_MAX);
    if (n == -1)
        return fail(L, "wifi_scan");
    if (n > ACE_WIFI_SCAN_MAX)
        n = ACE_WIFI_SCAN_MAX;
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 4);
        set_str(L, "ssid", aps[i].ssid);
        set_int(L, "rssi", aps[i].rssi);
        set_int(L, "channel", aps[i].channel);
        lua_pushboolean(L, aps[i].secured);
        lua_setfield(L, -2, "secured");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

// wifi_status(): { state, ssid, mac, last_error } and, when connected,
// rssi, channel, ip, netmask, gateway, dns (addresses as "a.b.c.d").
// state is "off", "idle", "connecting" or "connected".
static int l_wifi_status(lua_State *L)
{
    ace_wifi_status_t st;
    if (ace_wifi_status(&st) == -1)
        return fail(L, "wifi_status");
    lua_createtable(L, 0, 10);
    set_str(L, "state", (unsigned)st.state < 4 ? wifi_states[st.state] : "?");
    set_str(L, "ssid", st.ssid);
    char mac[18];
    snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", st.mac[0], st.mac[1], st.mac[2],
             st.mac[3], st.mac[4], st.mac[5]);
    set_str(L, "mac", mac);
    set_str(L, "last_error", st.last_error);
    if (st.state == ACE_WIFI_CONNECTED) {
        set_int(L, "rssi", st.rssi);
        set_int(L, "channel", st.channel);
    }
    set_ip(L, "ip", st.ip);
    set_ip(L, "netmask", st.netmask);
    set_ip(L, "gateway", st.gateway);
    set_ip(L, "dns", st.dns);
    return 1;
}

// --- NTP (<ace/ntp.h>)

// ntp_status(): { state, server, utc_offset (minutes), interval, last_sync,
// last_step_ms, last_error }; state is "off", "no_offset", "waiting" or "synced".
static int l_ntp_status(lua_State *L)
{
    static const char *const names[] = { "off", "no_offset", "waiting", "synced" };
    ace_ntp_status_t st;
    if (ace_ntp_status(&st) == -1)
        return fail(L, "ntp_status");
    lua_createtable(L, 0, 7);
    set_str(L, "state", (unsigned)st.state < 4 ? names[st.state] : "?");
    set_str(L, "server", st.server);
    set_int(L, "utc_offset", st.utc_offset);
    set_int(L, "interval", (lua_Integer)st.interval);
    set_int(L, "last_sync", (lua_Integer)st.last_sync);
    set_int(L, "last_step_ms", (lua_Integer)st.last_step_ms);
    set_str(L, "last_error", st.last_error);
    return 1;
}

// ntp_sync(): true; asks the server now and returns at once, see ntp_status.
static int l_ntp_sync(lua_State *L)
{
    return result(L, ace_ntp_sync(), "ntp_sync");
}

// path_resolve(cwd, path): path made absolute against cwd, with "." and
// ".." resolved.
static int l_path_resolve(lua_State *L)
{
    const char *cwd = luaL_checkstring(L, 1);
    const char *path = luaL_checkstring(L, 2);
    char out[PATH_MAX_ACE];
    if (!ace_path_resolve(cwd, path, out, sizeof out)) {
        errno = ENAMETOOLONG;
        return fail(L, path);
    }
    lua_pushstring(L, out);
    return 1;
}

// --- audio

static int l_beep(lua_State *L)
{
    return result(L, ace_beep(), "beep");
}

static int l_audio_volume(lua_State *L)
{
    int v = ace_audio_volume();
    if (v == -1)
        return fail(L, "audio_volume");
    lua_pushinteger(L, v);
    return 1;
}

static int l_audio_set_volume(lua_State *L)
{
    lua_Integer v = luaL_checkinteger(L, 1);
    // Out of int range is out of 0-100 too; C answers EINVAL for both.
    return result(L, ace_audio_set_volume(v < -1 || v > 1000 ? 1000 : (int)v), "audio_set_volume");
}

static int l_audio_speaker(lua_State *L)
{
    int v = ace_audio_speaker();
    if (v == -1)
        return fail(L, "audio_speaker");
    lua_pushboolean(L, v);
    return 1;
}

static int l_audio_set_speaker(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TBOOLEAN);
    return result(L, ace_audio_set_speaker(lua_toboolean(L, 1)), "audio_set_speaker");
}

// An envelope field: absent keeps the default, otherwise a non-negative integer.
static lua_Integer env_field(lua_State *L, int idx, const char *key, lua_Integer def)
{
    lua_getfield(L, idx, key);
    lua_Integer v = def;
    if (!lua_isnil(L, -1)) {
        v = luaL_checkinteger(L, -1);
        if (v < 0)
            luaL_error(L, "envelope field '%s' must not be negative", key);
    }
    lua_pop(L, 1);
    return v;
}

// Values past what C accepts are clamped to a value C refuses, so the answer is EINVAL.
static uint16_t clamp16(lua_Integer v)
{
    return v > 65535 ? 65535 : (uint16_t)v;
}

// synth_play(wave, hz, level [, env [, prio]]) -> handle
static int l_synth_play(lua_State *L)
{
    static const char *const waves[] = { "square", "sine", "triangle", "noise", NULL };
    static const char *const prios[] = { "low", "high", NULL };
    int wave = luaL_checkoption(L, 1, NULL, waves);
    lua_Integer hz = luaL_checkinteger(L, 2);
    lua_Integer level = luaL_checkinteger(L, 3);
    int prio = luaL_checkoption(L, 5, "low", prios);
    ace_adsr_t env;
    const ace_adsr_t *envp = NULL;
    if (!lua_isnoneornil(L, 4)) {
        luaL_checktype(L, 4, LUA_TTABLE);
        env.attack_ms = clamp16(env_field(L, 4, "attack", 5));
        env.decay_ms = clamp16(env_field(L, 4, "decay", 0));
        lua_Integer sus = env_field(L, 4, "sustain", 100);
        env.sustain = sus > 255 ? 255 : (uint8_t)sus;
        env.release_ms = clamp16(env_field(L, 4, "release", 50));
        envp = &env;
    }
    uint32_t uhz = hz < 0 || hz > 100000 ? 100000 : (uint32_t)hz;   // C refuses it
    int lv = level < -1 || level > 1000 ? 1000 : (int)level;
    int h = ace_synth_play(prio, wave, envp, uhz, lv);
    if (h == -1)
        return fail(L, "synth_play");
    lua_pushinteger(L, h);
    return 1;
}

static int l_synth_set(lua_State *L)
{
    lua_Integer h = luaL_checkinteger(L, 1);
    lua_Integer hz = luaL_checkinteger(L, 2);
    lua_Integer level = luaL_checkinteger(L, 3);
    int r = ace_synth_set(h < -1 || h > 1000000 ? -1 : (int)h, hz < 0 || hz > 100000 ? 100000 : (uint32_t)hz,
                          level < -1 || level > 1000 ? 1000 : (int)level);
    return result(L, r, "synth_set");
}

static int l_synth_release(lua_State *L)
{
    lua_Integer h = luaL_checkinteger(L, 1);
    return result(L, ace_synth_release(h < -1 || h > 1000000 ? -1 : (int)h), "synth_release");
}

// pcm_open(rate, bits, channels) -> fd (a plain integer: posix.write/close it)
static int l_pcm_open(lua_State *L)
{
    lua_Integer rate = luaL_checkinteger(L, 1);
    lua_Integer bits = luaL_checkinteger(L, 2);
    lua_Integer ch = luaL_checkinteger(L, 3);
    int fd = ace_pcm_open(rate < 0 || rate > 1000000 ? 1000000 : (uint32_t)rate,
                          bits < 0 || bits > 100 ? 100 : (int)bits, ch < 0 || ch > 100 ? 100 : (int)ch);
    if (fd == -1)
        return fail(L, "pcm_open");
    lua_pushinteger(L, fd);
    return 1;
}

// --- I2C

// i2c_transfer(addr, tx [, rxlen [, speed_hz]]) -> the rxlen bytes read ("" if none)
static int l_i2c_transfer(lua_State *L)
{
    lua_Integer addr = luaL_checkinteger(L, 1);
    size_t txlen;
    const char *tx = luaL_checklstring(L, 2, &txlen);
    lua_Integer rxlen = luaL_optinteger(L, 3, 0);
    lua_Integer speed = luaL_optinteger(L, 4, 0);
    luaL_argcheck(L, rxlen >= 0, 3, "negative length");
    if (rxlen > ACE_I2C_LEN_MAX || txlen > ACE_I2C_LEN_MAX) {
        errno = EINVAL;
        return fail(L, "i2c_transfer");
    }
    uint8_t rx[ACE_I2C_LEN_MAX];
    int r = ace_i2c_transfer(addr < -1 || addr > 1000 ? -1 : (int)addr,
                             speed < 0 || speed > 10000000 ? 10000000 : (uint32_t)speed, tx, txlen, rx,
                             (size_t)rxlen);
    if (r == -1)
        return fail(L, "i2c_transfer");
    lua_pushlstring(L, (const char *)rx, (size_t)rxlen);
    return 1;
}

static int l_i2c_scan(lua_State *L)
{
    uint8_t found[120];
    int n = ace_i2c_scan(found, sizeof found);
    if (n == -1)
        return fail(L, "i2c_scan");
    if (n > (int)sizeof found)
        n = sizeof found;
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_pushinteger(L, found[i]);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int luaopen_ace(lua_State *L)
{
    static const luaL_Reg functions[] = {
        { "ps", l_ps },
        { "mem_info", l_mem_info },
        { "mem_parts", l_mem_parts },
        { "cpu_times", l_cpu_times },
        { "temperature", l_temperature },
        { "kshell", l_kshell },
        { "reboot", l_reboot },
        { "halt", l_halt },
        { "tty_is_shown", l_tty_is_shown },
        { "gpu_terminal_mode", l_gpu_terminal_mode },
        { "mounts", l_mounts },
        { "mount", l_mount },
        { "eject", l_eject },
        { "open_files", l_open_files },
        { "format", l_format },
        { "partitions", l_partitions },
        { "sd_present", l_sd_present },
        { "sd_info", l_sd_info },
        { "path_resolve", l_path_resolve },
        { "config_has", l_config_has },
        { "config_get", l_config_get },
        { "config_set", l_config_set },
        { "config_unset", l_config_unset },
        { "config_entries", l_config_entries },
        { "wifi_connect", l_wifi_connect },
        { "wifi_on", l_wifi_on },
        { "wifi_off", l_wifi_off },
        { "wifi_forget", l_wifi_forget },
        { "wifi_scan", l_wifi_scan },
        { "wifi_status", l_wifi_status },
        { "ntp_status", l_ntp_status },
        { "ntp_sync", l_ntp_sync },
        { "beep", l_beep },
        { "audio_volume", l_audio_volume },
        { "audio_set_volume", l_audio_set_volume },
        { "audio_speaker", l_audio_speaker },
        { "audio_set_speaker", l_audio_set_speaker },
        { "synth_play", l_synth_play },
        { "synth_set", l_synth_set },
        { "synth_release", l_synth_release },
        { "pcm_open", l_pcm_open },
        { "i2c_transfer", l_i2c_transfer },
        { "i2c_scan", l_i2c_scan },
        { NULL, NULL },
    };
    luaL_newlib(L, functions);
    return 1;
}
