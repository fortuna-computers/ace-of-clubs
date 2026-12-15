# Example: the settings

Read a setting, give it a default when it is not set, write one and list them
all. The settings are the sections and keys of `system.conf` (see
[Configuration](../../user/configuration.md) and the
[`config`](../../user/apps/shell/config.md) command); a write goes to
`/sd/etc/system.conf`. See [ace/config.h](../ace/ace-config.md).

Usage: `settings`. It sets `demo.counter` on the SD card and adds one to it on
each run; remove it with `config unset demo.counter`.

## Example

C:

```c
#include <ace/config.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char value[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get("demo", "counter", "0", value, sizeof value) < 0) {
        perror("get");
        return 1;
    }
    int counter = atoi(value) + 1;
    snprintf(value, sizeof value, "%d", counter);
    if (ace_config_set("demo", "counter", value) < 0) {
        fprintf(stderr, "set: %s\n", strerror(errno));   // ENODEV: no SD card
        return 1;
    }
    printf("demo.counter is now %d\n", counter);

    ace_config_entry_t e;
    for (int i = 0; ace_config_entry(i, &e) == 0; i++)
        printf("%s.%s = %s%s\n", e.section, e.key, e.value, e.from_sd ? " (SD)" : "");
    return 0;
}
```

Lua:

```lua
local ace = require "ace"

local counter = tonumber(ace.config_get("demo", "counter", "0")) + 1
local ok, err = ace.config_set("demo", "counter", tostring(counter))
if not ok then
  io.stderr:write("set: ", err, "\n")   -- no SD card
  os.exit(1)
end
print("demo.counter is now " .. counter)

for _, e in ipairs(ace.config_entries()) do
  print(string.format("%s.%s = %s%s", e.section, e.key, e.value, e.from_sd and " (SD)" or ""))
end
```
