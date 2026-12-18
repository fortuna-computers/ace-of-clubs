# FAILURE (baseline run by the unattended queue, 2026-12-17, commit ae815af; Wi-Fi off during the run, restored to yes)

Host `make test` and `make examples-test` (33 C, 30 Lua, 3 Teal): all green.
Full `make board-test -v`, Wi-Fi off (`config set wifi.enabled no`): 1337 passed, 10 failed, 1 skipped in 1532 s; 50 retyped lines.
Rerun of the 7 failing files (test mode on, so Wi-Fi on and the link garbled): 114 passed, 6 failed, 12 skipped.

## Real (failed again on rerun)
- gfx.t:8 `/sys/tests/gputest`: `line 206: info.protocol_version == FC_PROTOCOL_VERSION`; the card answers protocol 7 (56 passed, 1 failed). The card's firmware and the kernel's constant disagree: flash the card or fix the constant.
- lua.t:78 `ls /sys/lualib | sort` and luasocket.t:6 `ls /sys/lualib`: the expected list lacks `tl_build.lua`, `tl_refs.lua`, `tl_run.lua`, `tl_stdlib.luac` (stale lists since the Teal work, 5.4).

## Flakes (passed on rerun)
- game.t:22 `/sys/tests/gametest`: `line 241: fps >= 50` (game_fps 45; 86 passed, 1 failed). Timing under load.
- games.t:35 (`game: image (memory): upload failed: I/O error` while snake ran) and games.t:77 (`grep -ci 'refused\|error' wm.log` gave 1, expected 0): same cause, an upload error to the card.
- tls.t:22 `fetch --cacert /sd/no/such.pem`: output had `nc: recv: Connection reset by peer` appended; passed on rerun.

## Unclear (ftpwin.t, test_tls.py)
- ftpwin.t:45, :46, :50 in the full run: sh's echo of the typed line was wrong 5 times (45, 50), so `wm list` at :46 saw the window of the previous step still open. In the rerun, ftpwin.t:39 failed the same way (echo wrong 5 times), then recovery failed and 12 lines were skipped. A garbled-link failure, not seen as a logic failure; the file passed no run in this session, so recheck it with Wi-Fi off.
- test_tls.py `test_no_verify`: timeout (60 s) waiting for the end marker; passed in the full run, failed only in the rerun.

## Run notes
- Ending a board run: `run.py` could not turn test mode off ("timed out", debug console garbled) and printed TEST MODE IS STILL ON. `make board-test-off` failed too until the board was reset by toggling RTS on the UART port and `testmode off` was typed right after the boot (the debug log is readable only a few seconds after a fresh boot; later it drops bytes). Test mode is now off and `wifi.enabled` is back to `yes` (checked in `/sd/etc/system.conf`).
- Turning Wi-Fi off for a run: kshell has no `config`; `config set` through the UART in normal mode (not in test mode, where it is not saved).
