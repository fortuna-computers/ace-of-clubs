# Example: the terminal's size

Ask the terminal how many rows and columns it has. The size is 24 x 80 until the
terminal reports its own, and there is no `SIGWINCH`: ask again when you need
it. See [termios.h](../posix/termios.md).

## Example

C:

```c
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(void)
{
    struct winsize ws;
    if (ioctl(1, TIOCGWINSZ, &ws) < 0) {
        perror("ioctl");
        return 1;
    }
    printf("%d rows, %d columns\n", ws.ws_row, ws.ws_col);
    return 0;
}
```

Lua:

```lua
local posix = require "posix"

local rows, cols = posix.winsize(1)
print(rows .. " rows, " .. cols .. " columns")
```
