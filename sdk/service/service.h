// The service manager's client library (task 3.14): list the services init
// supervises (programs/init), see one, and start, stop or restart it.
// Services are defined in system.conf's [services] section; init keeps them
// running (doc/user/apps/shell/init.md). Compiled into each program that
// uses it (ACE_SERVICE in the SDK's ace.mk / ace-program.cmake); talks to
// init over the message queue /init (doc/internals/services.md).
//
// Calls return 0 (service_list: the count), or -1 with errno: ECONNREFUSED
// (no /init queue: init is not answering), ETIMEDOUT (no reply in 5 s),
// ENOENT (no such service), EALREADY (start of a running one), EINVAL (bad
// name), or what init's start of the program failed with (start, restart).
// Not thread-safe.
#pragma once

#include <stdbool.h>
#include <time.h>

#define SERVICE_NAME_MAX  15    // [A-Za-z0-9_-], 1..15 characters
#define SERVICE_CMD_MAX   127   // "/path arg arg"
#define SERVICE_MAX       8     // services init keeps

typedef enum {
    SERVICE_STOPPED,   // not running: never started, stopped, or ended with code 0
    SERVICE_RUNNING,
    SERVICE_WAITING,   // ended at once: init starts it again after a pause
    SERVICE_FAILED,    // ended at once twice in a row, or could not start: not retried
} service_state;

typedef struct {
    char name[SERVICE_NAME_MAX + 1];
    char command[SERVICE_CMD_MAX + 1];
    service_state state;
    int pid;            // 0 when not running
    time_t started;     // last start (0: never)
    int restarts;       // automatic restarts since boot
    int last_exit;      // exit code of the last ending (-1: never ended)
    bool boot;          // named in init.services (started at boot)
} service_info;

// Up to max services into out, in system.conf's order; returns the count.
int service_list(service_info *out, int max);
int service_status(const char *name, service_info *out);
int service_start(const char *name);
int service_stop(const char *name);              // 0 also when it was not running
int service_restart(const char *name);           // stop (if running), then start
const char *service_state_name(service_state s); // "stopped", "running", "waiting", "failed"
