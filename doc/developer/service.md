# service.h

The service manager's client library: list the services `init` supervises, see one,
and start, stop or restart it. Services are the programs defined in `system.conf`'s
`[services]` section ([init](../user/apps/shell/init.md#services) describes them).
The library talks to `init` over the message queue `/init`
([how](../internals/services.md)).

It is in the SDK as `sdk/service/`, compiled into each program that uses it: add
`ACE_SERVICE` (its sources) to the program's sources, `SOURCES` in CMake, a
prerequisite in make. The SDK's compiler flags already have the header's folder.

    # CMake
    ace_program(svc SOURCES svc.c ${ACE_SERVICE})

Every call waits for `init`'s answer (up to 5 seconds). The calls are not
thread-safe.

## Functions

- `service_list`: the services, with their state.
- `service_status`: one service.
- `service_start`, `service_stop`, `service_restart`: control one.
- `service_state_name`: a state as text.

## service_info

```c fragment
typedef enum {
    SERVICE_STOPPED,   // not running: never started, stopped, or ended with code 0
    SERVICE_RUNNING,
    SERVICE_WAITING,   // ended at once: init starts it again after a pause
    SERVICE_FAILED,    // ended at once twice in a row, or could not start
} service_state;

typedef struct {
    char name[SERVICE_NAME_MAX + 1];      // up to 15 characters
    char command[SERVICE_CMD_MAX + 1];    // up to 127 characters
    service_state state;
    int pid;            // 0 when not running
    time_t started;     // last start (0: never)
    int restarts;       // automatic restarts since boot
    int last_exit;      // exit code of the last ending (-1: never ended)
    bool boot;          // named in init.services (started at boot)
} service_info;
```

`SERVICE_MAX` (8) is the most services `init` keeps.

## Errors

The calls return -1 and set `errno`:

| errno | Meaning |
|---|---|
| `ECONNREFUSED` | no `/init` queue: `init` is not answering |
| `ETIMEDOUT` | no answer in 5 seconds |
| `ENOENT` | no service by that name |
| `EALREADY` | start of a running service |
| `EINVAL` | a bad name (1-15 of `A-Z a-z 0-9 _ -`) |
| others | start, restart: what starting the program failed with (`ENOENT`, `ENOEXEC`, `ENOMEM`...) |

## service_list

### Synopsis

```c fragment
int service_list(service_info *out, int max);
```

### Description

Fills `out` with up to `max` services, in `system.conf`'s order. A running service
whose definition was removed is still listed until it ends.

### Return value

The number of services written, or -1 (errno set).

## service_status

### Synopsis

```c fragment
int service_status(const char *name, service_info *out);
```

### Description

Fills `out` with the service `name`.

### Return value

0, or -1 (errno set; `ENOENT`: no such service).

## service_start

### Synopsis

```c fragment
int service_start(const char *name);
```

### Description

Starts the service now. A failed or waiting service is started too, and its count of
quick endings is cleared. `init` reads `[services]` again first, so a service added
with `config set` can be started without a reboot.

### Return value

0, or -1 (errno set; `EALREADY`: already running).

## service_stop

### Synopsis

```c fragment
int service_stop(const char *name);
```

### Description

Ends the service's program (as `kill`, so it ends with 143) and returns once it has
ended (the kernel forces a busy program to stop after 2 seconds). A service that was
not running is left stopped.

### Return value

0 (also when it was not running), or -1 (errno set).

## service_restart

### Synopsis

```c fragment
int service_restart(const char *name);
```

### Description

`service_stop`, then `service_start`, in one request.

### Return value

0, or -1 (errno set).

## service_state_name

### Synopsis

```c fragment
const char *service_state_name(service_state s);
```

### Return value

`"stopped"`, `"running"`, `"waiting"` or `"failed"`.

## Example

```c
#include <service.h>
#include <stdio.h>

int main(void)
{
    service_info list[SERVICE_MAX];
    int n = service_list(list, SERVICE_MAX);
    if (n < 0) {
        perror("service_list");
        return 1;
    }
    for (int i = 0; i < n; i++)
        printf("%-15s %-8s %s\n", list[i].name,
               service_state_name(list[i].state), list[i].command);
    return 0;
}
```
