# spawn.h and sys/wait.h

Starting programs. There is no `fork` or `exec`: a program starts another with `posix_spawn`.

## Functions

**Supported:** `posix_spawn`, `posix_spawnp`, `posix_spawn_file_actions_init`, `posix_spawn_file_actions_destroy`, `posix_spawn_file_actions_adddup2`, `posix_spawn_file_actions_addclose`, `posix_spawnattr_init`, `posix_spawnattr_destroy`, `posix_spawnattr_setflags`, `posix_spawnattr_getflags`, `posix_spawnattr_setpgroup`, `posix_spawnattr_getpgroup`, `waitpid`, `getpid`

**Not supported:** `fork`, `vfork`, `exec*`, `wait`, `wait3`, `wait4`, `posix_spawnattr_setsigmask`

## Different from POSIX

- `posix_spawn_file_actions_adddup2` can only map onto descriptors 0, 1 and 2 (the child's standard input, output and error). Pipes, files and sockets all work as sources.
- `envp` must be `NULL` or `environ`: the child gets the parent's environment. `posix_spawn_file_actions_addclose` on a descriptor above 2 does nothing. Anything else is `ENOTSUP`.
- `POSIX_SPAWN_SETPGROUP` is the only attribute flag; with `posix_spawnattr_setpgroup(&attr, 0)` the child starts a new process group, which is how a shell makes a job.
- Only a file with the execute bit runs ([sys/stat.h](sys-stat.md)): any other file, or a folder, fails with `EACCES`.
- `posix_spawnp` searches `PATH`; with no `PATH` set it searches `/sys/sh:/sys/wm`. An empty `PATH` entry is the current directory.
- `waitpid(pid, &status, options)`: `pid` is a process id, or -1 for any child. Groups (`pid` 0 or below -1) fail with `EINVAL`, and `WNOHANG` is the only option. Every end reports as a normal exit (`WIFEXITED`) with code 128 + signal for a stopped process.

## Example

See [the spawn example](../examples/ex-spawn.md).
