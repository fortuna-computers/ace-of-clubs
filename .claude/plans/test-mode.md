# Plan: board test mode, the SD card's settings ignored and its files untouched (16.43)

## Goal
`make board-test` behaves as if the SD card held no settings, and leaves the card unchanged
except under `/sd/tmp/bt` (the tests' scratch folder). Today the runner reads the card's
`/sd/etc/system.conf`: Andre's `init.services = telnetd` made every reset slow (the 2026-12-16
battery took 1484 s instead of ~240 s), and `config set` in the tests rewrites that file.

## Decisions (Andre, 2026-12-16)
- A kernel **test mode**, not a runner trick: with it on, the config module reads the built-in
  `/sys/etc/system.conf` plus a RAM layer in place of `/sd/etc/system.conf`, and every
  `ace_config_set`/`unset` goes to that RAM layer. Nothing is written to `/sd/etc`.
- The RAM layer starts as `[init]\nsession = sh\n` (no window manager, no services), so the
  runner's own `config set init.session sh` and its restore step go away.
- The flag lives in **RTC memory** (`RTC_NOINIT_ATTR`, a magic word), not NVS and not a file:
  the card and flash stay untouched, and a power cycle leaves test mode by itself. Fallback if
  step 1 says it doesn't survive: an NVS key (this reverses "no NVS" in the config module's
  "Config storage" decision for this one flag; ask Andre before doing it).
- Allowed writes on the card during a run: `/sd/tmp/bt` only. Anything else a test writes
  on `/sd` is moved there or listed in step 4 for Andre's decision.

## Steps (one tested commit each; DEV session, see short-dev-sessions)
1. **Spike, no commit** (S): does a magic word in `RTC_NOINIT_ATTR` survive what the runner
   does between files: `Board.reset()` (RTS pulse on the CH340, `test/board/run.py`), a
   panic reboot (`crash.t`) and `reboot`? Try it with a throw-away kshell/console hack. Report
   per kind of reset. If the RTS reset clears it, stop and ask Andre (fallback above).
2. **Kernel** (M): `kernel/config/`. Interface, header `kernel/config.h`: add
   `void ace_config_test_mode(bool on)` is NOT exported to programs; keep it kernel-internal
   (a new `config_test.h` or kshell only) so the SDK ABI stays unchanged. The flag is read at
   boot (config init) into a RAM flag; the layer is a malloc'd string (<= 16 KB like the file),
   rebuilt to the default text at each boot. `config.c` reads layer 2 from RAM when on; writes
   reuse `config_parse.c`'s edit of text in memory, then store to RAM instead of the
   `.new`/rename path. Log one line at boot: `config: TEST MODE, /sd/etc/system.conf ignored`.
   Host tests in `kernel/config/test/` for the RAM layer (get, set, unset, overlay on the
   built-in defaults). Switching it: a kshell command `testmode on|off` (sets the RTC word;
   effect at the next reset) and a line in the boot log. Update `doc/internals/modules/kernel-config.md`
   and `doc/user/configuration.md` (one paragraph: what test mode is, that it is for the battery).
3. **Runner** (S): `test/board/run.py` turns it on after the first boot (through kshell over the
   debug USB port, `kernel/tools/kshell-drive.sh`), resets, runs, and turns it off at the end in a
   `finally`; drop `session_sh`. An aborted run needs no cleanup beyond a power cycle or
   `testmode off`. `test/board/README.md` and COVERAGE note it. `config.t` keeps checking
   a hand-edited `/sd/etc/system.conf`: that test is about the card, so it needs test mode
   off for its own section (it can `testmode off` + reboot itself or be marked as the one
   test that runs with the card's file: decide while writing it, tell Andre).
4. **Audit** (S, a report in the commit message, fixes only if trivial): list what the tests
   write on `/sd` outside `/sd/tmp/bt` (e.g. service logs in `/sd/var/log`, `httpd`/`git`/`ide`
   files, `/sd/home`), grep `test/board/*.t` and `test_*.py`. For each: move under
   `/sd/tmp/bt` or ask Andre. Then one clean full run (the TEST track's `/test`) and compare
   the card's tree before and after (`ls -lR /sd` diff) as the acceptance check.

## Needs
Nothing outside the repo. The board for steps 1-3 (TEST.lock while flashing).
Expected result: a full battery near the old ~240 s.
