# Example: a pseudo-terminal

Open a pty, run a program with the slave side as its terminal, and read what it
prints from the master side. This is what the `term` program does with a shell
(and a terminal emulator would with a widget). See [pty.h](../posix/pty.md). Lua
has no `openpty`.

## Example

C:

```c
#include <pty.h>
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

int main(void)
{
    int master, slave;
    if (openpty(&master, &slave, NULL, NULL, NULL) < 0) {
        perror("openpty");
        return 1;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, slave, 0);
    posix_spawn_file_actions_adddup2(&fa, slave, 1);
    posix_spawn_file_actions_adddup2(&fa, slave, 2);

    char *argv[] = { "echo", "hello from the slave side", NULL };
    pid_t pid;
    if (posix_spawnp(&pid, "echo", &fa, NULL, argv, environ) != 0) {
        fprintf(stderr, "cannot start echo\n");
        return 1;
    }
    posix_spawn_file_actions_destroy(&fa);
    close(slave);   // keep only the master here

    int status;
    waitpid(pid, &status, 0);
    char buf[128];
    ssize_t n = read(master, buf, sizeof buf - 1);
    if (n > 0) {
        buf[n] = '\0';
        printf("the terminal said: %s", buf);
    }
    close(master);
    return 0;
}
```
