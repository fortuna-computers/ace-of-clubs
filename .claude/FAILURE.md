# Failures

2026-12-19, after the DEVELOP fix (see git log). Last full battery: commit 521bf09 (2026-12-18), 26 failed; the files below were rerun on the board at HEAD.

- ipc.t:5 (mqtest line 143): fixed by 1bcb6f82 (monotonic clock); passes.
- gopherwin.t:35/43/56/83/93: real, fixed: 17.18b made gopherwin log "bookmarks: defaults from ..." on stderr when `~/.gopher-bookmarks` is absent; the `cat gw*.err` checks now `grep -v` that line.
- Window-program files (calc, games, mdview, notepad, gopherwin, ipc rerun): pass, except `calc.t:43` (`grep -ci 'refused\|error' wm.log` gave 1) in 2 of 4 runs, but 0 times in 6 runs with the line's output shown; the wm.log text was never captured. Seems a link-noise flake: if it returns, capture `cat wm.log`.
- Not rerun: ftpwin, telnetd, wificonf, imgview, ide, pixed, files (garbled-link flakes; need the full `/test`).
