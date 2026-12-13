# Example: a pipe between two programs

What `sh` does for `ls /sys | wc -l`: make a pipe, start `ls` with the write end
as its standard output and `wc` with the read end as its standard input, close
both ends in the parent, and wait for both. Closing the parent's copy of the
write end matters: the reader sees end of file only when **every** copy is
closed. See [spawn.h](../posix/spawn.md) and [unistd.h](../posix/unistd.md).

## Example

C:

```c
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static pid_t start(char *const argv[], int in, int out)
{
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (in >= 0)
        posix_spawn_file_actions_adddup2(&fa, in, 0);
    if (out >= 0)
        posix_spawn_file_actions_adddup2(&fa, out, 1);
    pid_t pid = -1;
    if (posix_spawnp(&pid, argv[0], &fa, NULL, argv, environ) != 0)
        pid = -1;
    posix_spawn_file_actions_destroy(&fa);
    return pid;
}

int main(void)
{
    int fds[2];
    if (pipe(fds) < 0) {
        perror("pipe");
        return 1;
    }
    char *ls[] = { "ls", "/sys", NULL };
    char *wc[] = { "wc", "-l", NULL };
    pid_t a = start(ls, -1, fds[1]);
    pid_t b = start(wc, fds[0], -1);
    close(fds[0]);
    close(fds[1]);
    if (a < 0 || b < 0) {
        fprintf(stderr, "cannot start the programs\n");
        return 1;
    }
    int status;
    waitpid(a, &status, 0);
    waitpid(b, &status, 0);
    return 0;
}
```

Lua:

```lua
local posix = require "posix"

local r, w = posix.pipe()
local a = assert(posix.spawnp({ "ls", "/sys" }, { stdout = w }))
local b = assert(posix.spawnp({ "wc", "-l" }, { stdin = r }))
r:close()
w:close()
posix.wait(a)
posix.wait(b)
```
