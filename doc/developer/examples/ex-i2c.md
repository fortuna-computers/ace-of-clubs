# Example: the I2C bus

Scan the bus, then read bytes from a device: write one register number and read
back some bytes, in **one transaction**. The clock chip at address 0x68 belongs
to the kernel: programs may read it and write only its RAM
([ace/i2c.h](../ace/ace-i2c.md)). To read the time, see
[the time example](ex-time.md). See [ace/i2c.h](../ace/ace-i2c.md) and the
[`i2c`](../../user/apps/shell/i2c.md) command. In Lua the same two calls are `ace.i2c_scan()` and `ace.i2c_transfer()`.

Usage: `i2cread ADDR REG COUNT` with numbers in C style (`0x50`).

## Example

C:

```c
#include <ace/i2c.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    uint8_t found[ACE_I2C_ADDR_MAX];
    int n = ace_i2c_scan(found, sizeof found);
    if (n < 0) {
        perror("scan");
        return 1;
    }
    printf("%d device(s):", n);
    for (int i = 0; i < n && i < (int)sizeof found; i++)
        printf(" 0x%02x", found[i]);
    printf("\n");

    if (argc != 4)
        return 0;
    int addr = (int)strtol(argv[1], NULL, 0);
    uint8_t reg = (uint8_t)strtol(argv[2], NULL, 0);
    size_t count = (size_t)strtol(argv[3], NULL, 0);
    uint8_t data[ACE_I2C_LEN_MAX];
    if (count > sizeof data)
        count = sizeof data;
    if (ace_i2c_transfer(addr, 0, &reg, 1, data, count) < 0) {
        fprintf(stderr, "read 0x%02x: %s\n", addr, strerror(errno));
        return 1;
    }
    for (size_t i = 0; i < count; i++)
        printf("%02x ", data[i]);
    printf("\n");
    return 0;
}
```

Lua:

```lua
local ace = require "ace"

local found = assert(ace.i2c_scan())
io.write(#found, " device(s):")
for _, addr in ipairs(found) do io.write(string.format(" 0x%02x", addr)) end
print()

if #arg == 3 then
  local addr, reg, count = tonumber(arg[1]), tonumber(arg[2]), tonumber(arg[3])
  -- Write the register number, then read count bytes, in one transaction.
  local data = assert(ace.i2c_transfer(addr, string.char(reg), count))
  print((data:gsub(".", function(c) return string.format("%02x ", c:byte()) end)))
end
```
