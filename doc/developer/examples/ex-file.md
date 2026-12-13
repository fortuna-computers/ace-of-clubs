# Example: read and write a file

Write a text file on the SD card, then read it back line by line. Relative paths
start at the current directory. See [stdio.h](../posix/stdio.md).

## Example

C:

```c
#include <stdio.h>

int main(void)
{
    FILE *f = fopen("/sd/example.txt", "w");
    if (f == NULL) {
        perror("/sd/example.txt");
        return 1;
    }
    fprintf(f, "first line\nsecond line\n");
    fclose(f);

    f = fopen("/sd/example.txt", "r");
    if (f == NULL) {
        perror("/sd/example.txt");
        return 1;
    }
    char line[128];
    while (fgets(line, sizeof line, f) != NULL)
        printf("read: %s", line);
    fclose(f);
    return 0;
}
```

Lua:

```lua
local f = assert(io.open("/sd/example.txt", "w"))
f:write("first line\nsecond line\n")
f:close()

for line in io.lines("/sd/example.txt") do
  print("read: " .. line)
end
```
