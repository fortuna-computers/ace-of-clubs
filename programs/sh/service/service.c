// service: list, show, start, stop and restart the services init keeps (task 3.14b).
//
//   service                      list
//   service status|start|stop|restart NAME
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <service.h>

static int usage(void)
{
    fprintf(stderr, "usage: service [status|start|stop|restart NAME]\n");
    return 2;
}

// ENOENT and ECONNREFUSED say more here than strerror does.
static int fail(const char *verb, const char *name)
{
    const char *why = strerror(errno);
    if (errno == ENOENT)
        why = "no such service";
    else if (errno == ECONNREFUSED)
        why = "init is not answering";
    else if (errno == EALREADY)
        why = "already running";
    if (name)
        fprintf(stderr, "service: %s %s: %s\n", verb, name, why);
    else
        fprintf(stderr, "service: %s: %s\n", verb, why);
    return 1;
}

static int list(void)
{
    service_info all[SERVICE_MAX];
    int n = service_list(all, SERVICE_MAX);
    if (n < 0)
        return fail("list", NULL);
    printf("%-15s %-8s %5s %-4s %s\n", "NAME", "STATE", "PID", "BOOT", "COMMAND");
    for (int i = 0; i < n; i++)
        printf("%-15s %-8s %5d %-4s %s\n", all[i].name, service_state_name(all[i].state),
               all[i].pid, all[i].boot ? "yes" : "no", all[i].command);
    return 0;
}

static int status(const char *name)
{
    service_info s;
    if (service_status(name, &s) < 0)
        return fail("status", name);
    char when[24] = "never";
    if (s.started != 0) {
        struct tm tm;
        localtime_r(&s.started, &tm);
        strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    }
    printf("name: %s\ncommand: %s\nstate: %s\npid: %d\nstarted: %s\nrestarts: %d\n",
           s.name, s.command, service_state_name(s.state), s.pid, when, s.restarts);
    if (s.last_exit < 0)
        printf("last exit: none\n");
    else
        printf("last exit: %d\n", s.last_exit);
    printf("boot: %s\nlog: /sd/var/log/%s.log\n", s.boot ? "yes" : "no", s.name);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1)
        return list();
    if (argc != 3)
        return usage();
    const char *verb = argv[1], *name = argv[2];
    int (*call)(const char *) = NULL;
    if (strcmp(verb, "status") == 0)
        return status(name);
    if (strcmp(verb, "start") == 0)
        call = service_start;
    else if (strcmp(verb, "stop") == 0)
        call = service_stop;
    else if (strcmp(verb, "restart") == 0)
        call = service_restart;
    else
        return usage();
    return call(name) < 0 ? fail(verb, name) : 0;
}
