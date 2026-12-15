// init's services: the table and the supervision rules (see init_service.h).
#include "init_service.h"

#include <ace/config.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "service_proto.h"

struct svc {
    service_info info;
    int quick;          // endings at once in a row
    time_t restart_at;  // WAITING: when to start it again
    bool defined;       // in [services] at the last read
};

static struct svc table[SERVICE_MAX];
static int count;

static struct svc *find(const char *name)
{
    for (int i = 0; i < count; i++)
        if (strcmp(table[i].info.name, name) == 0)
            return &table[i];
    return NULL;
}

// One [services] entry: update the known service or add it.
static void define(const char *name, const char *command, bool log)
{
    if (!service_name_ok(name) || command[0] == '\0' || strlen(command) > SERVICE_CMD_MAX) {
        if (log)
            fprintf(stderr, "init: service '%s': bad definition (name: 1-%d of A-Z a-z 0-9 _ -; "
                            "command: 1-%d characters); skipped\n",
                    name, SERVICE_NAME_MAX, SERVICE_CMD_MAX);
        return;
    }
    struct svc *s = find(name);
    if (s == NULL) {
        if (count == SERVICE_MAX) {
            if (log)
                fprintf(stderr, "init: service '%s': more than %d services; skipped\n", name,
                        SERVICE_MAX);
            return;
        }
        s = &table[count++];
        *s = (struct svc){ .info = { .state = SERVICE_STOPPED, .last_exit = -1 } };
        strcpy(s->info.name, name);
    }
    strcpy(s->info.command, command);
    s->defined = true;
}

// Mark the services named in init.services (space-separated).
static void read_boot_list(bool log)
{
    char list[ACE_CONFIG_VALUE_MAX + 1];
    for (int i = 0; i < count; i++)
        table[i].info.boot = false;
    if (ace_config_get("init", "services", "", list, sizeof list) < 0) {
        if (log)
            fprintf(stderr, "init: init.services: %s\n", strerror(errno));
        return;
    }
    // Words split by hand: the kernel exports no strtok_r.
    for (char *p = list + strspn(list, " \t"); *p != '\0'; p += strspn(p, " \t")) {
        char *name = p;
        p += strcspn(p, " \t");
        if (*p != '\0')
            *p++ = '\0';
        struct svc *s = find(name);
        if (s != NULL && s->defined)
            s->info.boot = true;
        else if (log)
            fprintf(stderr, "init: init.services: no service '%s' in [services]; skipped\n", name);
    }
}

void svc_load(bool log)
{
    for (int i = 0; i < count; i++)
        table[i].defined = false;
    ace_config_entry_t e;
    int i = 0;
    for (; ace_config_entry(i, &e) == 0; i++)
        if (strcmp(e.section, "services") == 0)
            define(e.key, e.value, log);
    if (errno != ENOENT && log)
        fprintf(stderr, "init: reading [services] stopped at entry %d: %s\n", i, strerror(errno));

    // Forget the services whose definition is gone, unless running.
    int kept = 0;
    for (int j = 0; j < count; j++)
        if (table[j].defined || table[j].info.pid != 0)
            table[kept++] = table[j];
    count = kept;
    read_boot_list(log);
}

// Start s's process now. 0, or the errno the spawn failed with (s is then failed).
static int start_now(struct svc *s)
{
    pid_t pid = svc_spawn(s->info.name, s->info.command);
    if (pid < 0) {
        int err = errno;
        fprintf(stderr, "init: service %s: can't start '%s': %s\n", s->info.name,
                s->info.command, strerror(err));
        s->info.state = SERVICE_FAILED;
        s->info.pid = 0;
        return err;
    }
    s->info.state = SERVICE_RUNNING;
    s->info.pid = (int)pid;
    s->info.started = svc_now();
    fprintf(stderr, "init: service %s started (pid %d)\n", s->info.name, (int)pid);
    return 0;
}

// The rules for a process that ended without being asked: exit 0 means it
// finished on purpose; otherwise it is started again, at once if it ran
// SVC_QUICK_EXIT s or more, else after SVC_RETRY_PAUSE s, and the
// SVC_TRIES-th ending at once in a row makes it failed.
static void after_end(struct svc *s, int code, time_t now)
{
    s->info.pid = 0;
    s->info.last_exit = code;
    if (code == 0 || !s->defined) {
        s->info.state = SERVICE_STOPPED;
        s->quick = 0;
        fprintf(stderr, "init: service %s ended (exit %d)\n", s->info.name, code);
        return;
    }
    if (now - s->info.started >= SVC_QUICK_EXIT) {
        s->quick = 0;
        s->info.state = SERVICE_WAITING;
        s->restart_at = now;
        fprintf(stderr, "init: service %s ended (exit %d); starting it again\n", s->info.name, code);
        return;
    }
    if (++s->quick >= SVC_TRIES) {
        s->info.state = SERVICE_FAILED;
        fprintf(stderr, "init: service %s ended at once %d times (exit %d); not starting it again\n",
                s->info.name, s->quick, code);
        return;
    }
    s->info.state = SERVICE_WAITING;
    s->restart_at = now + SVC_RETRY_PAUSE;
    fprintf(stderr, "init: service %s ended (exit %d); starting it again in %d s\n", s->info.name,
            code, SVC_RETRY_PAUSE);
}

bool svc_ended(pid_t pid, int code)
{
    for (int i = 0; i < count; i++) {
        struct svc *s = &table[i];
        if (s->info.pid != 0 && s->info.pid == (int)pid) {
            after_end(s, code, svc_now());
            return true;
        }
    }
    return false;
}

void svc_tick(void)
{
    time_t now = svc_now();
    for (int i = 0; i < count; i++) {
        struct svc *s = &table[i];
        if (s->info.state == SERVICE_WAITING && now >= s->restart_at) {
            s->info.restarts++;
            start_now(s);
        }
    }
}

void svc_boot(void)
{
    svc_load(true);
    for (int i = 0; i < count; i++)
        if (table[i].info.boot)
            start_now(&table[i]);
}

int svc_list(service_info *out, int max)
{
    svc_load(false);
    int n = 0;
    for (; n < count && n < max; n++)
        out[n] = table[n].info;
    return n;
}

int svc_status(const char *name, service_info *out)
{
    svc_load(false);
    struct svc *s = find(name);
    if (s == NULL)
        return ENOENT;
    *out = s->info;
    return 0;
}

// Stop s's process (if any) and wait for it: s is stopped.
static void stop_now(struct svc *s)
{
    if (s->info.state == SERVICE_RUNNING) {
        s->info.last_exit = svc_terminate(s->info.pid);
        fprintf(stderr, "init: service %s stopped (exit %d)\n", s->info.name, s->info.last_exit);
    }
    s->info.state = SERVICE_STOPPED;
    s->info.pid = 0;
}

// A start by hand clears the count of endings at once (not restarts).
static int start_by_hand(struct svc *s)
{
    if (!s->defined)
        return ENOENT;
    s->quick = 0;
    return start_now(s);
}

int svc_start(const char *name)
{
    svc_load(false);
    struct svc *s = find(name);
    if (s == NULL)
        return ENOENT;
    if (s->info.state == SERVICE_RUNNING)
        return EALREADY;
    return start_by_hand(s);
}

int svc_stop(const char *name)
{
    svc_load(false);
    struct svc *s = find(name);
    if (s == NULL)
        return ENOENT;
    stop_now(s);
    return 0;
}

int svc_restart(const char *name)
{
    svc_load(false);
    struct svc *s = find(name);
    if (s == NULL)
        return ENOENT;
    stop_now(s);
    return start_by_hand(s);
}
