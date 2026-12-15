// init's services (task 3.14a): the table of services defined in system.conf's
// [services], the supervision rules, and the requests the queue /init carries
// (init_ctl.c). The rules are plain C over the table and the clock; the
// process work (spawn, stop, the log file) is behind the svc_spawn,
// svc_terminate and svc_now functions below (init_child.c on the board, fakes
// in test/test_init_service.c).
#pragma once

#include <stdbool.h>
#include <sys/types.h>
#include <time.h>

#include "service.h"

#define SVC_QUICK_EXIT  2   // seconds: a service ending sooner ended "at once"
#define SVC_RETRY_PAUSE 5   // seconds to wait before starting it again then
#define SVC_TRIES       2   // endings at once in a row before it is failed

// Read [services] and init.services again, keeping the state of services
// already known by name. A running service whose definition is gone stays
// (and is listed) until it ends. log: report bad definitions and unknown
// names in init.services on stderr (at boot; requests re-read silently).
void svc_load(bool log);

// At boot: read the definitions and start every service in init.services.
void svc_boot(void);

// The process pid ended with code (a kill shows as 128 + signal). Returns
// true if it was a service's, which is then stopped, waiting or failed.
bool svc_ended(pid_t pid, int code);

// Start the waiting services whose pause is over.
void svc_tick(void);

// The requests (each re-reads the definitions first). svc_list returns the
// count (up to max); the others 0 or an errno value (ENOENT: no such
// service, EALREADY: start of a running one, or what the spawn failed with).
int svc_list(service_info *out, int max);
int svc_status(const char *name, service_info *out);
int svc_start(const char *name);
int svc_stop(const char *name);
int svc_restart(const char *name);

// Process work, outside the rules:
// Start the service's command ("/path arg arg", split on spaces) in its own
// process group, in /, stdin at EOF, stdout and stderr to its log file.
// Returns the pid, or -1 with errno.
pid_t svc_spawn(const char *name, const char *command);
// End pid (SIGTERM) and wait for it; returns its exit code (-1: unknown).
int svc_terminate(pid_t pid);
time_t svc_now(void);
