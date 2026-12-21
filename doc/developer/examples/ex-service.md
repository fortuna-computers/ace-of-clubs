# Example: a service

A service is a program that `init` starts and keeps running: it needs nothing
special, only to run until it is stopped. `init` runs it in `/`, with standard
input at end-of-file, and appends its standard output and error to
`/sd/var/log/NAME.log`; stopping it (`service stop`) ends it like `kill`, and
a program that dies with a non-zero code is started again (see
[init](../../user/apps/shell/init.md#services)). See [service.h](../service-h.md)
to control services from a program.

This one writes a line every 10 seconds with the free memory, which is a
simple way to watch the computer over a day. Output is buffered when it goes to
a file, so it flushes after each line.

## Example

C:

```c
#include <ace/mem.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

int main(void)
{
    for (;;) {
        ace_mem_info_t mem;
        if (ace_mem_info(&mem) == 0) {
            time_t now = time(NULL);
            char stamp[32];
            strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&now));
            printf("%s psram_free=%zu internal_free=%zu\n", stamp, mem.psram.free, mem.internal.free);
            fflush(stdout);
        }
        sleep(10);
    }
}
```

Lua:

```lua
local ace = require "ace"
local posix = require "posix"

while true do
  local mem = ace.mem_info()
  print(string.format("%s psram_free=%d internal_free=%d",
    os.date("%Y-%m-%d %H:%M:%S"), mem.psram.free, mem.internal.free))
  io.stdout:flush()
  posix.sleep(10)
end
```

To run it, copy the program to the SD card (`/sd/bin/memlog`; for the Lua
version, `/sd/bin/memlog.lua`) and define the service in your settings. A Lua
script is run by the interpreter:

```sh
config set services.memlog /sd/bin/memlog
config set services.memlog-lua '/sys/sh/lua /sd/bin/memlog.lua'
config set init.services memlog        # start it at every boot
service start memlog                   # or now, without a reboot
tail /sd/var/log/memlog.log
```
