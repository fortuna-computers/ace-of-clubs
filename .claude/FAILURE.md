# Failures

2026-12-18, commit 521bf09 (no DEV.lock). Host `make test` green, `make examples-test` green (33 C, 30 Lua, 3 Teal).
Board battery: 1378 passed, 26 failed, 21 skipped (1765 s). The debug link was garbled again: "182 typed lines came back garbled and were typed again", and "sh's echo of the typed line was wrong 5 times" in several files. Test mode is off after the run.

## Real failure (failed in both runs)
- ipc.t:5 `/sys/tests/mqtest`: 91 passed, 1 failed. `mqtest line 143: ms >= 250 && ms < 1000 (errno 116 Connection timed out)`: a timed mq wait that returned ETIMEDOUT outside 250..1000 ms (looks like a timing bound on a loaded board, or a real timeout error: check what line 143 waits on).

## Flakes (different lines failed on the rerun, mostly in the garbled-link files)
The 14 files with failures were rerun once: 208 passed, 16 failed. Which lines failed changed between runs, and `telnetd.t`, `test_git_net.py` setup, `wificonf.t`, `imgview.t`, `ide.t`, `pixed.t` passed on the rerun.
- Window-program files (wm start, `wm list`, kill `wm.pid`, `ls /mq`, `grep refused|error wm.log`): calc.t, files.t, games.t, gopherwin.t, ide.t, imgview.t, mdview.t, notepad.t, pixed.t, wificonf.t. First run: calc.t:25, files.t:41/46, games.t:59/77, gopherwin.t:52/56/82/87, ide.t:43, imgview.t:21, mdview.t:38/43, notepad.t:48/53, pixed.t:25/43/49, wificonf.t:22. Rerun: calc.t:43, games.t:35/51/75/80, gopherwin.t:65/67/70, mdview.t:23/31/34, notepad.t:50.
- ftpwin.t: first run :39 (`sleep 5; wm list`) with a recovery failure; rerun :57, :61 (`lua h.lua x b`) with a recovery failure.
- telnetd.t:52/56/66 (first run only), test_git_net.py setup (first run only).

The pattern (window launch then `wm list` coming back empty, or the WM not closing) points at the garbled debug link or the WM start being slow, not at one test. gopherwin.t:56/67 (`cat gw*.err`) and mdview.t:31/34 (`grep ... mdview.err`) failed too: they are the image-loading checks from 17.1/17.6, so check them by hand once the link is clean.
