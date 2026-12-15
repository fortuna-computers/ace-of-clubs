# ace/sys.h

CPU load and the chip's temperature, for system monitors (the window manager's panel uses them).

The calls return -1 and set `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

## Functions

- [`ace_cpu_times`](#ace_cpu_times)
- [`ace_temperature`](#ace_temperature)

## ace_cpu_times

### Synopsis

```c fragment
#define ACE_CPU_CORES 2

typedef struct {
    uint64_t busy_us[ACE_CPU_CORES];    // time each core spent outside its idle task, since boot
    uint64_t total_us[ACE_CPU_CORES];   // time since boot, per core
} ace_cpu_times_t;

int ace_cpu_times(ace_cpu_times_t *out);
```

Lua: `ace.cpu_times()` returns `{ busy = {c0, c1}, total = {c0, c1} }`, in microseconds (integers).

### Description

Fills `*out` with how long each of the two cores has been busy and how long it has run, both since boot. A core is busy when it runs anything but its idle task. One sample says little; the load over an interval is the difference of two samples. `busy_us` never decreases between calls, so the difference is safe in unsigned arithmetic (it can lag a little while a core idles):

```c fragment
ace_cpu_times_t a, b;
ace_cpu_times(&a);
sleep(1);
ace_cpu_times(&b);
for (int c = 0; c < ACE_CPU_CORES; c++)
    printf("core %d: %d%%\n", c,
           (int)(100 * (b.busy_us[c] - a.busy_us[c]) / (b.total_us[c] - a.total_us[c])));
```

### Return value

0, or -1.

### Errors

- `EFAULT`: `out` is `NULL`.

## ace_temperature

### Synopsis

```c fragment
int ace_temperature(int *tenths_c);
```

Lua: `ace.temperature()` returns the temperature in degrees Celsius as a number (`41.5`).

### Description

Stores the die temperature of the processor chip, in tenths of a degree Celsius (415 is 41.5 C). It reads warmer than the room, since the chip heats itself, and is accurate to about 2 C. The sensor works between -10 and 80 C.

### Return value

0, or -1.

### Errors

- `EFAULT`: `tenths_c` is `NULL`.
- `EIO`: the sensor failed.
