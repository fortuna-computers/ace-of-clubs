# Failures

2026-12-20, full battery at c66caf26 (DEV.lock present; tree clean at HEAD). Host `make test` ok.

Board: 1552 passed, 183 failed, 1 skipped (2488 s; graphics card detected: yes, but it stopped answering mid-run).

## Real failures (rerun, same result)
- boot.t:43: `ls /sys | grep -c .` expected 15, got 16 (14.27 added a `/sys` folder, `chip8`; the test was not updated).
- boot.t:72: `ls /sys/doc/user/apps/gui | head -3` expected README.md, calc.md, files.md; got README.md, calc.md, chip8.md (chip8.md was added; test not updated).
- examples-test: 1 failed, `doc/developer/rss.md:122` C example has no `main` (link: "cannot find entry symbol main").

## Hardware / environment, not rerunnable as code failures
- ~165 failures are cascades of the window manager or graphics card not responding: `wm: can't reach the window manager: Connection timed out / No such file or directory` (wm.t 18, gopherwin 14, web 13, ide 12, scrsaver 11, mdview 10, mail 10, weather 8, news 8, term 7, rss 7, imgview 7, geminiwin 7, notepad 5, pixed/hexedit/help/games 4, ...); `gpu.t`/acetest line 376 `ace_gpu_terminal_mode() == 0 (errno 5 I/O error)`; `syscalls.lua` `fd >= 3 (errno 19 No such device)`.
- A rerun of `boot gpu i2c wm` saw "graphics card: no": the Pico card is not detected now. Check its wiring/power, then rerun the full `/test`.
- i2c.t:11 (`i2c_scan` lists 0x68) and i2c.t:59 (`clock_settime`): the RTC at 0x68 is not answering; same suspicion (wiring/hardware).
- First window-manager failure is early in the run (after ftpwin.t), so everything GUI after it is unproven.
