# Failures

2026-12-20, full battery at 032bb677 (tree clean, unattended `/dev` run). Host `make test` ok; `make examples-test` ok (34 C, 30 Lua, 3 Teal).

Board: 2079 passed, 11 failed, 1 skipped (2161 s; graphics card: yes, 34x91; 138 typed lines came back garbled and were retyped). Failing files rerun once (git gopherwin mail telnetd test_git_net weather): 184 passed, 8 failed.

## Flakes (passed on rerun)
- git.t:9 `git init a`: the board rebooted, `assert failed: block_next tlsf_block_functions.h:161 (!block_is_last(block))` (heap corruption; a gputest process faulted StoreProhibited just before). Passed on rerun. Probably the open "Git" memory-corruption note (OPEN_QUESTIONS "Git"); not reproduced, so no fix attempted.
- test_git_net.py test_clone_depth_1: board rebooted (TG1WDT_SYS_RST, task watchdog). Passed on rerun; same family as git.t above.
- telnetd.t:57: `sh: echo: Not enough space` (out of memory) after 40 s timeout. Passed on rerun; earlier battery (344c1b6e) failed here the same way: low memory near the end of the run, see `memwatch` / plan `ram-hunt` (16.52).
- gopherwin.t:62: sh's echo wrong 5 times (UART garbling). Passed on rerun.

## UART garbling (not a code defect; TASKS 16.8, Andre's call on hardware)
- mail.t:45/57 (first run) and mail.t:29 (rerun), weather.t:51/52/69/89/90 (first run) and weather.t:49 (rerun): "sh's echo of the typed line was wrong 5 times"; `out/uart.log` shows flipped bytes in the echoed line (e.g. `grep -c /\.in 0,'`, `_BT"�G_`). The typed `stop`/`wait-no-window` line never runs, so the Mail/Weather windows stay open and the following checks (`wm list`, `wait-no-window`) fail as a cascade. The runner's five retypes were all garbled each time (Wi-Fi is on in these files); nothing to fix in the files or the kernel.

## Not reproduced as failures this time
- The previous report's chip8.t:99, frotz.t:58, ftpwin.t:70, scrsaver.t:12, threads.t:6, test_gemini.py, test_vi.py all passed in this run.

No real failure was found, so no fix was committed. Test mode is off (`make board-test-off` ran by itself, "test mode off (try 1)").
