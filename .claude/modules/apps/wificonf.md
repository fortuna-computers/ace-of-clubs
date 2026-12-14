# Wi-Fi config app (`/sys/wm/wificonf`, task 9.4a)

The window version of `wifi` (8.2): status, scan, pick a network, password, Wi-Fi on/off, forget. C with the widget library. Opened only by "Configure..." in the WM's Wi-Fi drop-down (not in the Start menu); the WM launches the fixed path `WM_WIFI_APP` (`wm.h`) and raises its window if its own copy still runs (`start_open_app`).

## Code map

- `programs/wm/wificonf/wificonf.c`: `main`, the window and widgets, callbacks, the scan thread.
- `programs/wm/wificonf/wificonf_text.[ch]`: plain C, host-tested: list rows (`wc_rows` drops hidden SSIDs and merges duplicates, `wc_row_text`), status lines, scan and save-warning texts.
- `programs/wm/wificonf/test/test_wificonf.c`: host tests (in `make test`).
- `programs/wm/wm/wm_status.c` (`wm_wifi_items`), `wm_barparts.c`, `wm_start.c` (`start_open_app`): the WM side.
- `test/board/wificonf.t`: board smoke test.

## Behavior

- Fixed-size window "Wi-Fi", no menus. A 1 s `ui_timer` polls `ace_wifi_status` and updates the labels, the check box and what is enabled.
- One scan at start (when Wi-Fi is on) and on Scan: `ace_wifi_scan` blocks ~2 s, so it runs in a detached thread that writes the result to a pipe watched with `ui_watch_fd`. Errors show as the list's single row.
- Connect... (or Enter on a row): password input box for secured networks (8..63 bytes), then `ace_wifi_connect`; a wrong password shows later as the status's "Error:" line. Forget asks Yes/No. The "Wi-Fi on" box acts at once.
- Outside the WM: exit 1; any argument: usage, exit 2.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-08, Wi-Fi config app as built (9.4a).** Plan followed (`wificonf.md`, developed and deleted). `wc_save_warning` returns only the tail ("but it won't last a reboot (no SD card)") and the app writes "Done, <tail>."; status lines are 48 bytes, so a 32-byte SSID in "Status: Connected to X" is cut at a character boundary; the window is 300x290 and fixed; a list row is the SSID padded or cut to 20 chars, "*", dBm, channel. The board test spawns, lists and kills in one Lua line (long typed lines got garbled by the UART noise and left a window behind).
- **2026-12-08, Wi-Fi config app (9.4a) planned.** A C program on `sdk/ui`, `/sys/wm/wificonf` (the CLI keeps `wifi`): one window with status (incl. MAC), a "Wi-Fi on" check box, Forget (Yes/No), a network list filled by a scan in a thread (pipe + `ui_watch_fd`), Connect... (password input box). Opened only from the WM's Wi-Fi drop-down: a separator and "Configure..." after the info lines (no MAC line there); not in the Start menu. The WM launches it by a fixed path and raises the copy it launched instead of starting another. Why: C is ready now (Lua binding not built); one window is the fewest clicks; a live window during the 2 s scan. Andre's choices; plan `.claude/plans/wificonf.md`.

## Open

- Hidden networks are not listed (no "Other..." button); a scan hitting EBUSY is not retried; raise tracks only the copy the WM launched.
