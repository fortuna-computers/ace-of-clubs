# Example: run a program and wait for it

Start `ls /sys` as a new process and wait for it to end. There is no `fork`:
`posix_spawnp` starts a program by name (searching `PATH`, and `/sys/sh:/sys/wm:/sd/bin` when it is
not set). The child shares the terminal. See [spawn.h](../posix/spawn.md).

## Example

C:

```c
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>

extern char **environ;

int main(void)
{
    char *argv[] = { "ls", "/sys", NULL };
    pid_t pid;
    int err = posix_spawnp(&pid, "ls", NULL, NULL, argv, environ);
    if (err != 0) {
        fprintf(stderr, "spawn: error %d\n", err);
        return 1;
    }
    int status;
    if (waitpid(pid, &status, 0) < 0) {
        perror("waitpid");
        return 1;
    }
    printf("ls ended with status %d\n", WEXITSTATUS(status));
    return 0;
}
```

Lua:

```lua
local posix = require "posix"

local pid = assert(posix.spawnp({ "ls", "/sys" }))
local _, code = posix.wait(pid)
print("ls ended with status " .. code)
```
