# Example: list a directory

List the entries of a directory with their types and sizes. FAT has no `.` and
`..` entries, so they are not listed. The listing is a snapshot taken by
`opendir`. See [dirent.h](../posix/dirent.md) and [sys/stat.h](../posix/sys-stat.md).

## Example

C:

```c
#include <dirent.h>
#include <stdio.h>
#include <sys/stat.h>

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    DIR *d = opendir(dir);
    if (d == NULL) {
        perror(dir);
        return 1;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char path[256];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) == 0)
            printf("%c %8ld %s\n", S_ISDIR(st.st_mode) ? 'd' : '-', (long)st.st_size,
                   e->d_name);
    }
    closedir(d);
    return 0;
}
```

Lua:

```lua
local posix = require "posix"

local dir = arg[1] or "."
local names = assert(posix.dir(dir))
table.sort(names)
for _, name in ipairs(names) do
  local st = posix.stat(dir .. "/" .. name)
  if st then
    print(st.type == "dir" and "d" or "-", st.size, name)
  end
end
```
