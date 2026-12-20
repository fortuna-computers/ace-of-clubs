# Failures

2026-12-20, full battery at 344c1b6e (tree clean). Host `make test` ok; `make examples-test` ok (34 C, 30 Lua, 3 Teal).

Board: 1747 passed, 9 failed, 1 skipped (2310 s; graphics card: yes, 34x91; 30 typed lines came back garbled and were retyped).

The rerun of the failing files was stopped on Andre's request, so none of these is classified flake vs. real by a rerun.

## Failures
- chip8.t:99 and frotz.t:58: `grep -ci 'refused\|error' wm.log` expected 0, got 1 (the WM logged an error or refusal while the window ran).
- ftpwin.t:70: `export HOME=$PWD` -> `sh: export: command not found` (known: sh has no `export`; the test needs updating).
- scrsaver.t:12: `starfield: can't open the screen: No such device` (ENODEV from full screen; same family as the earlier game.t/gamelua.t fullscreen failures).
- telnetd.t:54: timeout waiting for the end-of-command marker; the board shell printed `sh: echo: Not enough space` (out of memory).
- threads.t:6: threadtest `FAIL line 189: counter == (long)ADDERS * ADDS` (185 passed, 1 failed): a lost update in the shared counter test.
- test_gemini.py, test_git_net.py: setup, "the board rebooted"; debug log `gpio_install_isr_service(568): GPIO isr service already installed`.
- test_vi.py: setup, "the board rebooted"; debug log `esp-x509-crt-bundle: Failed to verify certificate` (from a previous TLS test).
