# Example: processes, memory and the CPU

What `ps` and the Settings app's Processes page show: the processes with their
memory, the two heaps, the load of each core and the chip's temperature. The
load needs two samples: it is the difference between them. See
[ace/proc.h](../ace/ace-proc.md), [ace/mem.h](../ace/ace-mem.md) and
[ace/sys.h](../ace/ace-sys.md).

Usage: `sysinfo`.

## Example

C:

```c
#include <ace/mem.h>
#include <ace/proc.h>
#include <ace/sys.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    ace_proc_info_t procs[32];
    int n = ace_proc_list(procs, 32);
    if (n < 0) {
        perror("ps");
        return 1;
    }
    for (int i = 0; i < n && i < 32; i++)
        printf("%-4d %-15s %5zu KB\n", procs[i].pid, procs[i].name, procs[i].mem_psram / 1024);

    ace_mem_info_t mem;
    if (ace_mem_info(&mem) == 0)
        printf("PSRAM: %zu of %zu KB free; internal RAM: %zu of %zu KB free\n",
               mem.psram.free / 1024, mem.psram.total / 1024,
               mem.internal.free / 1024, mem.internal.total / 1024);

    ace_cpu_times_t a, b;
    ace_cpu_times(&a);
    sleep(1);
    ace_cpu_times(&b);
    for (int c = 0; c < ACE_CPU_CORES; c++)
        printf("core %d: %d%% busy\n", c,
               (int)(100 * (b.busy_us[c] - a.busy_us[c]) / (b.total_us[c] - a.total_us[c])));

    int tenths;
    if (ace_temperature(&tenths) == 0)
        printf("%d.%d C\n", tenths / 10, tenths % 10);
    return 0;
}
```

Lua:

```lua
local ace = require "ace"
local posix = require "posix"

for _, p in ipairs(ace.ps()) do
  print(string.format("%-4d %-15s %5d KB", p.pid, p.name, p.mem_psram // 1024))
end

local mem = ace.mem_info()
print(string.format("PSRAM: %d of %d KB free; internal RAM: %d of %d KB free",
  mem.psram.free // 1024, mem.psram.total // 1024,
  mem.internal.free // 1024, mem.internal.total // 1024))

local a = ace.cpu_times()
posix.sleep(1)
local b = ace.cpu_times()
for c = 1, #a.busy do
  print(string.format("core %d: %d%% busy", c - 1,
    100 * (b.busy[c] - a.busy[c]) // (b.total[c] - a.total[c])))
end

print(string.format("%.1f C", ace.temperature()))
```
