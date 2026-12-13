# Example: read a key (raw mode)

Normally the terminal edits a line and gives it to the program at Enter. To get
each key as it is typed, switch off `ICANON` (and `ECHO`) and always put the
terminal back before leaving. See [termios.h](../posix/termios.md).

## Example

C:

```c
#include <stdio.h>
#include <termios.h>
#include <unistd.h>

int main(void)
{
    struct termios saved, raw;
    if (tcgetattr(0, &saved) < 0) {
        perror("tcgetattr");
        return 1;
    }
    raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;      // wait for at least one byte
    raw.c_cc[VTIME] = 0;
    tcsetattr(0, TCSANOW, &raw);

    printf("Press a key: ");
    fflush(stdout);
    unsigned char c;
    if (read(0, &c, 1) == 1)
        printf("\nyou pressed 0x%02x\n", c);

    tcsetattr(0, TCSANOW, &saved);
    return 0;
}
```

Lua:

```lua
local posix = require "posix"

local saved = posix.tcgetattr(0)
posix.tcsetattr(0, { icanon = false, echo = false, vmin = 1 })
io.write("Press a key: ")
io.flush()
local key = posix.read(0, 1)
posix.tcsetattr(0, saved)
print(string.format("\nyou pressed 0x%02x", key:byte()))
```

An arrow key or a function key arrives as several bytes (an escape sequence,
such as `ESC [ A`): read more bytes, with `VMIN` 0 and a `VTIME` to tell a lone
Esc from the start of a sequence.
