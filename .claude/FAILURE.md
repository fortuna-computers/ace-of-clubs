# Test battery: 2026-12-14, commit f5f2269 (unattended, DEV.lock held by the driver)

Host `make test`: all passed. `make examples-test`: 24 C, 16 Lua checked, 1 failed.
Board `make board-test`: 925 passed, 14 failed, 1 skipped (1043 s). Rerun of the failing files: 52 passed, 7 failed.

## Failures (real: repeat on rerun)

- **examples-test: doc/developer/gui/ui-md.md:93 (C example)**
  - Seen: "ex uses symbols the kernel does not export: ui_md_new" (sdk/check_program.cmake:41). The `ui_md` widget is not in the SDK's symbols.txt / not linked into the example build.
- **test_ssh.py (5 tests)**: test_unknown_key_answered_no, test_unknown_key_answered_yes_then_wrong_passwords, test_known_key_and_ctrl_c_at_the_prompt, test_changed_key_is_refused, test_no_terminal_no_question
  - Seen: "WARNING: THE HOST KEY FOR [192.168.4.30]:2222 HAS CHANGED ... Host key verification failed", so the prompt the tests wait for never appears. `/sd/home/.ssh/known_hosts` has a stale line for `[192.168.4.30]:2222` (and an older one for `192.168.4.30`) from a previous run's sshd key; the test expects it empty/untouched. Looks like a test-state problem (known_hosts not reset between runs, sshd host key regenerated per run), not an ssh client bug. Same failure on the rerun with a new key fingerprint.
- **gfx.t:8 `/sys/tests/gputest`**: "FAIL line 203: info.protocol_version == FC_PROTOCOL_VERSION (errno 16 Device or resource busy)" (56 passed, 1 failed); on rerun also "line 412: card_mode() == FC_MODE_TERMINAL". Possibly the card left in a bad state by a previous test; not investigated.
- **luasocket.t:6 `ls /sys/lualib`**: expected list lacks the new `ui.so` (got has an extra `ui.so` line). Stale expectation since 9.2.14a: the test file needs `ui.so` added.

## Flakes (passed on rerun)

- gpu.t:6 (`acetest gpu`: "line 203 ... Device or resource busy", same signature as gfx.t:8, on the first run).
- help.t:22/26/30 and mdview.t:23/27: "can't reach the window manager: No such file or directory" (WM not up; matches the known WM startup glitch, task 16.4). mdview.t failed again on the rerun run list output only as listed; it is not in the rerun's failure list, so it passed.
- programs.t:12 `acetest`: "FAIL line 252: b.busy_us[c] >= a.busy_us[c] (errno 14 Bad address)", 82 passed 1 failed; passed on rerun. New to this report (busy_us read-back, check whether it recurs).

## Skips

- test_destructive.py: by design.

## Warnings

- "12 typed lines came back garbled and were typed again" (known UART garbling, STATUS.md).
