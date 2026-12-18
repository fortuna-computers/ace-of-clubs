# Plan: hunt the internal RAM drain (16.52)

Andre, 2026-12-18: after about 33 minutes of normal use the system monitor showed internal RAM 92% used (21 KB free) while PSRAM was 38% used; every program then failed to start (`sh: fetch: Not enough space`, a task stack needs a contiguous internal block: `proc.c:34` `STACK_INTERNAL_MAX` 16 KB, `fetch` asks for 16 KB). A reboot fixed it; he cannot reproduce it. Goal: find out what takes internal RAM, with tools that work whether or not it reproduces on demand.

## Two tools, one number

Everything reads **`ace_mem_info`** (`<ace/mem.h>`, doc `doc/developer/ace/ace-mem.md`): per heap `total`, `free`, `largest` (the biggest block that can still be allocated: this is what fails first), `min_free`. Watch **internal `free` and `largest`**.

### 1. `memwatch`: a logger for real use (catches the case that will not reproduce)

A small text program in `/sys/sh` (`programs/sh/memwatch/`; standard C, SDK only; a new program, Andre approves the name):

- `memwatch` prints one line: `internal free/largest/min_free, psram free/largest, processes, open windows? (no: processes only)`.
- `memwatch -l FILE [-i SECONDS]` appends one CSV line per interval (default 60 s: `uptime,int_free,int_largest,int_min,psram_free,nprocs`) and keeps going until killed; run it in the background from the shell or from `init` (a service entry, see `service`) so it runs in daily use. It must itself use almost no memory (no buffers over 1 KB, 8 KB stack).
- When `int_largest` falls under 24 KB it also appends the process list (name, pid, per-process internal use if `<ace/proc.h>` has it; else just names), so the log shows who was running when it got tight.
- Andre runs it for a few days. When RAM drains, the CSV shows **when** (step shape = one event; slope = a leak) and the tail shows **what was running**.

### 2. `soak`: a loop that provokes it on the bench

A host-side script `test/board/soak.py` on top of `run.py` (the runner already drives the shell over the UART), not part of the 3-minute battery (a `soak` mode, minutes to hours, like the `destructive` flag). It runs scenario groups in a loop and reads `memwatch` (one-line form) before and after each; a scenario passes if the internal `free` after N rounds is within a tolerance (suggest 2 KB, but see step 2) of the value after round 1, and `largest` does not shrink. It prints a table: scenario, rounds, free drift per round, largest drift. The scenarios, from the likeliest to the least:

| Scenario | Round |
|---|---|
| spawn | `hello` run, 200 times; a pipeline `a \| b \| c`; a failing program (`crash`); `leak 0 FILE` |
| fetch | `fetch -o /sd/x URL` HTTP and HTTPS, 50 times; a failing one (bad host, refused, certificate error) 50 times |
| net | `wifi off`/`wifi on`, `ntp sync`, `ping`, `host`, 20 times |
| files | create, write, read, delete on `/sd` and `/tmp`; `ls -l` of big folders; `tmpfile` |
| gui | open and close each window program, 30 times each: needs a shell way to start a window program and close its window (check `wm` / `programs/wm/wm/` for a command; if none, a `wm close` or a `wmtest` helper is a small addition for Andre to approve), `term` windows, `files` browsing, a window dragged and resized |
| images | `imgsmoke` on each fixture 50 times; imgview open/close |
| sockets | `nc`/`httpd` connections 100 times; `telnetd` login/logout |
| threads/ipc | `threadtest`, `mq`, `svctest` loops |
| idle | 30 minutes doing nothing but the WM clock, the system monitor window and NTP: does it drift alone? |

The GUI part needs the card; without it the `% needs card` tests skip, so make `soak.py` skip the gui scenarios the same way.

## Steps

1. `memwatch` (one-line mode first), host-built check of the CSV writer if it has pure parts; board test `test/board/memwatch.t`: output has the fields, numbers are sane (`free <= total`, `largest <= free`), `-l` writes a line per interval.
2. **Calibrate**: run `soak.py` on a fresh boot with nothing running to learn the noise (the heap moves a few hundred bytes by itself); set the tolerance from it, not from a guess.
3. `soak.py` with the `spawn`, `fetch`, `net` and `files` scenarios; run; fix or report what drifts.
4. The `gui`, `images`, `sockets`, `threads` scenarios.
5. Make a failed start say what ran out: `loader.c`/`proc_spawn.c` log the internal `free`/`largest` and the stack size asked when they return `ENOMEM`, and `sh` prints `cannot start fetch: out of internal memory (need 16 KB, largest free block 9 KB)` instead of `Not enough space` (the kernel's ESP_LOG line goes to the debug console; the shell message needs a small ABI-visible errno or text: Andre decides, it touches the process interface).
6. Whatever step 3-4 find is its own fix (a new task each, numbered 16.52a, b...), not part of this plan.
7. Docs, same commits: `doc/user/apps/shell/memwatch.md` (+ `README.md` list), `doc/user/troubleshooting.md` (a "programs will not start: Not enough space" entry that says to run `memwatch` and reboot), `.claude/COVERAGE.md` (memwatch.t, soak), `test/board/README.md` (the soak mode).

## Design points (Andre approved all three, 2026-12-18)

1. A new program `memwatch` in `/sys/sh` (recommended) against a new `ps`-style option; `ps` already exists? (check `doc/user/apps/shell/` and kshell before writing: if `ps -m` or `free` prints the numbers, add the CSV logger there instead of a new program).
2. Run `memwatch -l` from `init` always (costs about 1 KB and one line a minute to the SD card; recommended while 16.52 is open) or only by hand.
3. Step 5 touches how a failed start is reported (kernel to shell).

## Out of scope

Fixing what is found (separate tasks); PSRAM leaks (it was 38% and fine; `memwatch` records it anyway); a general profiler or allocation tracer (ESP-IDF's `heap_trace` could be a later tool if the log points to the kernel and not to a program: note, do not build).

## Risk

An internal-RAM drain with no program running (WM, lwIP, Wi-Fi buffers, the card driver) will show in the `idle` scenario and in the CSV between program runs; if so the cause is in the kernel and needs `heap_trace` (ask first: it is a new build option).
