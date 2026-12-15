// Host unit tests for init's services (init_service.c): the supervision rules
// on a fake clock, and reading [services] and init.services from a fake
// configuration. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ace/config.h>

#include "init_service.h"

// --- Fakes -------------------------------------------------------------------

static time_t now = 1000;
static pid_t next_pid = 10;
static int spawns, spawn_error;
static char last_spawned[SERVICE_NAME_MAX + 1];
static pid_t terminated;

time_t svc_now(void) { return now; }

pid_t svc_spawn(const char *name, const char *command)
{
    (void)command;
    if (spawn_error != 0) {
        errno = spawn_error;
        return -1;
    }
    spawns++;
    snprintf(last_spawned, sizeof last_spawned, "%s", name);
    return next_pid++;
}

int svc_terminate(pid_t pid)
{
    terminated = pid;
    return 143;
}

// The configuration: [services] entries (and one of another section), and init.services.
static ace_config_entry_t entries[16];
static int n_entries;
static const char *boot_list = "";

static void config(const char *section, const char *key, const char *value)
{
    ace_config_entry_t *e = &entries[n_entries++];
    snprintf(e->section, sizeof e->section, "%s", section);
    snprintf(e->key, sizeof e->key, "%s", key);
    snprintf(e->value, sizeof e->value, "%s", value);
}

int ace_config_entry(int i, ace_config_entry_t *entry)
{
    if (i >= n_entries) {
        errno = ENOENT;
        return -1;
    }
    *entry = entries[i];
    return 0;
}

int ace_config_get(const char *section, const char *key, const char *dflt, char *buf, size_t size)
{
    assert(strcmp(section, "init") == 0 && strcmp(key, "services") == 0);
    (void)dflt;
    snprintf(buf, size, "%s", boot_list);
    return 0;
}

// --- Helpers -----------------------------------------------------------------

static service_info info(const char *name)
{
    service_info s;
    assert(svc_status(name, &s) == 0);
    return s;
}

// Reset the fakes to one service "d" (and the table: every known service stopped and forgotten).
static void reset(void)
{
    n_entries = 0;
    boot_list = "";
    service_info list[SERVICE_MAX];
    int n = svc_list(list, SERVICE_MAX);
    for (int i = 0; i < n; i++)
        svc_stop(list[i].name);
    svc_load(false);   // forgets them all: no definitions, nothing running
    assert(svc_list(list, SERVICE_MAX) == 0);
    config("other", "d", "/not/a/service");
    config("services", "d", "/sys/sh/d -x");
    spawns = 0;
    spawn_error = 0;
}

// --- Supervision -------------------------------------------------------------

static void test_ends_after_running_a_while(void)
{
    reset();
    assert(svc_start("d") == 0);
    service_info s = info("d");
    assert(s.state == SERVICE_RUNNING && s.pid > 0 && s.started == now && s.restarts == 0);
    assert(strcmp(s.command, "/sys/sh/d -x") == 0 && s.last_exit == -1 && !s.boot);
    now += 10;
    assert(svc_ended(s.pid, 1));
    svc_tick();   // at once
    service_info t = info("d");
    assert(t.state == SERVICE_RUNNING && t.pid != s.pid && t.restarts == 1 && t.last_exit == 1);
    assert(spawns == 2);
}

static void test_quick_endings(void)
{
    reset();
    assert(svc_start("d") == 0);
    now += 1;
    assert(svc_ended(info("d").pid, 1));
    assert(info("d").state == SERVICE_WAITING && info("d").pid == 0);
    now += 4;
    svc_tick();
    assert(info("d").state == SERVICE_WAITING && spawns == 1);   // 5 s pause
    now += 1;
    svc_tick();
    assert(info("d").state == SERVICE_RUNNING && spawns == 2 && info("d").restarts == 1);
    // The second ending at once in a row: failed, no start after.
    now += 1;
    assert(svc_ended(info("d").pid, 2));
    assert(info("d").state == SERVICE_FAILED && info("d").last_exit == 2);
    now += 60;
    svc_tick();
    assert(info("d").state == SERVICE_FAILED && spawns == 2);
    // A start by hand clears it, and the count of quick endings: one more is only waiting.
    assert(svc_start("d") == 0 && info("d").state == SERVICE_RUNNING);
    assert(info("d").restarts == 1);   // a start by hand isn't counted
    now += 1;
    svc_ended(info("d").pid, 1);
    assert(info("d").state == SERVICE_WAITING);
}

static void test_exit_zero_is_stopped(void)
{
    reset();
    assert(svc_start("d") == 0);
    now += 1;
    assert(svc_ended(info("d").pid, 0));
    now += 10;
    svc_tick();
    assert(info("d").state == SERVICE_STOPPED && spawns == 1 && info("d").last_exit == 0);
}

static void test_stop_and_start_by_hand(void)
{
    reset();
    assert(svc_start("d") == 0);
    pid_t pid = info("d").pid;
    assert(svc_start("d") == EALREADY);
    assert(svc_stop("d") == 0 && terminated == pid);
    service_info s = info("d");
    assert(s.state == SERVICE_STOPPED && s.pid == 0 && s.last_exit == 143);
    assert(svc_ended(pid, 143) == false);   // already reaped by the stop
    terminated = 0;
    assert(svc_stop("d") == 0 && terminated == 0);   // stop of a stopped one
    // restart: stop (if running), then start.
    assert(svc_restart("d") == 0 && info("d").state == SERVICE_RUNNING);
    pid = info("d").pid;
    assert(svc_restart("d") == 0 && terminated == pid && info("d").pid != pid);
    // A waiting one becomes stopped, with nothing to end.
    now += 1;
    svc_ended(info("d").pid, 1);
    terminated = 0;
    assert(svc_stop("d") == 0 && terminated == 0 && info("d").state == SERVICE_STOPPED);
    now += 10;
    svc_tick();
    assert(info("d").state == SERVICE_STOPPED);
    // Unknown names.
    assert(svc_start("nope") == ENOENT && svc_stop("nope") == ENOENT);
    assert(svc_restart("nope") == ENOENT);
    service_info x;
    assert(svc_status("nope", &x) == ENOENT);
}

static void test_spawn_failure(void)
{
    reset();
    spawn_error = ENOEXEC;
    assert(svc_start("d") == ENOEXEC);
    assert(info("d").state == SERVICE_FAILED && info("d").pid == 0);
    spawn_error = 0;
    assert(svc_start("d") == 0);
}

static void test_definition_gone(void)
{
    reset();
    config("services", "e", "/e");
    assert(svc_start("d") == 0 && svc_start("e") == 0);
    pid_t pid = info("d").pid;
    n_entries = 0;   // both definitions removed
    config("services", "e", "/e");
    service_info list[SERVICE_MAX];
    assert(svc_list(list, SERVICE_MAX) == 2);   // d still running, still listed
    now += 10;
    assert(svc_ended(pid, 1));
    svc_tick();
    assert(svc_list(list, SERVICE_MAX) == 1 && strcmp(list[0].name, "e") == 0);   // not restarted
    assert(svc_start("d") == ENOENT);
}

// --- Configuration -----------------------------------------------------------

static void test_config(void)
{
    reset();
    config("services", "bad.name", "/x");
    config("services", "empty", "");
    char key[16];
    for (int i = 0; i < 8; i++) {   // with d: 9 good ones, the 9th skipped
        snprintf(key, sizeof key, "s%d", i);
        config("services", key, "/sys/sh/s");
    }
    service_info list[SERVICE_MAX + 2];
    assert(svc_list(list, SERVICE_MAX + 2) == SERVICE_MAX);
    assert(strcmp(list[0].name, "d") == 0 && strcmp(list[7].name, "s6") == 0);
    assert(svc_start("s7") == ENOENT && svc_start("empty") == ENOENT);

    // init.services: unknown names and extra spaces; the boot flag.
    boot_list = "  s1   nope  d ";
    svc_boot();
    assert(spawns == 2);
    assert(info("d").boot && info("s1").boot && !info("s2").boot);
    assert(info("d").state == SERVICE_RUNNING && info("s1").state == SERVICE_RUNNING);
    boot_list = "";   // re-read at each request
    assert(!info("d").boot);
}

int main(void)
{
    test_ends_after_running_a_while();
    test_quick_endings();
    test_exit_zero_is_stopped();
    test_stop_and_start_by_hand();
    test_spawn_failure();
    test_definition_gone();
    test_config();
    puts("test_init_service: all passed");
    return 0;
}
