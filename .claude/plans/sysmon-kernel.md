# 9.18a System monitor, kernel: `<ace/sys.h>` (CPU times, temperature)

## Goal
Two new system calls, `ace_cpu_times` and `ace_temperature`, in a new header `<ace/sys.h>`, with Lua bindings and tests. The WM panel (9.18b) uses them. Effort S.

## Decisions
See `modules/apps/gui.md` Decisions "System monitor (9.18) planned". What the code needs beyond it:

```c
// sdk/include/ace/sys.h
#define ACE_CPU_CORES 2
typedef struct {
    uint64_t busy_us[ACE_CPU_CORES];   // time each core spent outside its idle task, since boot
    uint64_t total_us[ACE_CPU_CORES];  // time since boot, per core
} ace_cpu_times_t;
int ace_cpu_times(ace_cpu_times_t *out);   // 0, or -1: EFAULT (out NULL)
int ace_temperature(int *tenths_c);        // 0, or -1: EFAULT (NULL), EIO (sensor failed)
```

- Load over an interval = Δbusy / Δtotal (the caller keeps the previous sample).
- Lua (`programs/lualib/ace.so/ace.c`, next to `l_mem_info` at line ~101): `ace.cpu_times()` returns `{ busy = {c0, c1}, total = {c0, c1} }` (µs, integers); `ace.temperature()` returns a number in °C (`41.5`); failure `nil, message, errno` like `mem_info`.

## Steps
1. **CPU times** (`kernel/proc/proc_ace.c`, a `proc_ace_cpu_times` wrapper like `proc_ace_mem_info` at line 132): for each core, `total_us` = `esp_timer_get_time()`; `busy_us` = total minus the run-time counter of `xTaskGetIdleTaskHandleForCore(core)` (`ulTaskGetRunTimeCounter`; the counter is µs from esp_timer, u64: `kernel/sdkconfig.defaults:56-58`; kshell's `tasks` reads the same counters, `kernel/kshell/kshell_sys.c:90-103`). Clamp busy to [0, total].
2. **Temperature driver** `kernel/drivers/temp/temp.c` + public `kernel/drivers/temp.h` (`int temp_read(int *tenths_c)`): ESP-IDF `temperature_sensor` (`driver/temperature_sensor.h`), range −10…80 °C, installed and enabled on the first read under a mutex, kept enabled after. Log one line at the first read (`temp: sensor on, 41.5 C`), and log failures with the ESP error name. Add the folder to `kernel/main/CMakeLists.txt`'s `SRC_DIRS` and `esp_driver_tsens` to its requirements (and to the component comment list at the top). This is an ESP-IDF component, not a new library.
3. `proc_ace_temperature` → `temp_read`; map a driver error to `EIO`.
4. `sdk/symbols.txt`: `ace_cpu_times proc_ace_cpu_times`, `ace_temperature proc_ace_temperature` (procedure: `modules/kernel/syscalls.md` "Adding a symbol"). New header `sdk/include/ace/sys.h`.
5. Lua bindings (above).
6. Tests (below).
7. Docs: new page `doc/developer/ace/ace-sys.md` (the format of `ace-mem.md`: synopsis, Lua, description: die temperature, reads warmer than the room, about ±2 °C; busy/total meaning and how to get a percentage, with a short example), a line in `doc/developer/ace/README.md`, the Lua list in `doc/developer/lua/lua-ace.md`. If the kernel's driver pages are generated from header comments (STATUS: 12.2), comment `drivers/temp.h` in the same style so its page is generated. Add `drivers/temp` to `modules/kernel/drivers.md`'s Code map.

## Tests
- `programs/tests/acetest/acetest.c` (next to the `ace_mem_info` checks at line ~197):
  - `ace_cpu_times(NULL)` → -1, `EFAULT`; `ace_temperature(NULL)` → -1, `EFAULT`.
  - Two samples ~100 ms apart (busy loop between them): each `total_us` grows; each `busy_us` ≤ `total_us` and does not shrink; at least one core's busy grows.
  - `ace_temperature` → 0 and the value is between 100 and 900 (10.0-90.0 °C). This doubles as the smoke test for the sensor, which hasn't been used before. If the board says otherwise, stop and tell Andre.
  - Two reads in a row both succeed (the sensor stays enabled).
- `test/board/lua.t` (next to the `mem_info` line 27): `ace.cpu_times()` has two cores, with busy ≤ total; `ace.temperature()` is a number between 10 and 90.
- Board run: `make board-test BOARD_TEST_ARGS="programs lua"`.

## Open
- Nothing.
