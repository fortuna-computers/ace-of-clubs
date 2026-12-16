# FAILURE (TEST, 2026-12-16, commit a9d58ca; board rebooted before the run)

Host `make test` green (ran earlier at ea1eb54, no code change since), `make examples-test` 30 Lua OK (C skipped, no toolchain in that shell).
Full `make board-test`: 1177 passed, 13 failed, 2 skipped in 1484 s (expected ~240 s; "235 typed lines came back garbled and were typed again").
Andre's guess for the slowness: telnetd starting on every reset (not verified).
Rerun of the 11 failing files once (554 s): 241 passed, 17 failed.

## Real (fail on both runs)
- gpu.t:6 `/sys/tests/acetest gpu` and programs.t:12 `/sys/tests/acetest`: `line 161: ace_fs_open_files() == 0 (errno 16 Device or resource busy)`, `line 164: ace_fs_open_files() == 1 (errno 0)`. 78/77 passed, 2 failed.
  (the first, aborted run at ea1eb54 showed the same two)

## Flaky / garbled-echo (failed once, different or no failure on rerun)
- Passed on rerun: git.t (setup), ntp.t:78, pixed.t:25/31, test_git_net.py (setup: "the board rebooted"), test_vi.py test_page_keys_act_as_ctrl_f_and_b.
- Failed in both runs but at different lines (echo garbling, "typed line was wrong 5 times"): httpd.t (118 first run; 98,100,146,148,156,157,165 on rerun), settings.t:27, wm.t (77,81 first; 65,79 rerun).
- Failed only on rerun: telnetd.t:37,44,54,65,66 (54 timed out waiting for `_BTE_` with "sh: echo: Not enough space" on the first run too).
- Common pattern: lines typed to sh come back garbled and are retyped; window-program tests (settings, wm, pixed) and httpd/telnetd are the affected ones. Suspect UART/terminal link load or the slow boot (telnetd), not the individual tests. Needs investigation.
