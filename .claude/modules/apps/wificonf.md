# Wi-Fi config app (`/sys/wificonf`, task 9.4a)

The window version of `wifi` (8.2): status, scan, pick a network, password, Wi-Fi on/off, forget. C with the widget library. Opened only by "Configure..." in the WM's Wi-Fi drop-down (not in the Start menu); the WM launches the fixed path `WM_WIFI_APP` (`wm.h`) and raises its window if its own copy still runs (`start_open_app`).

## Code map

- `programs/wificonf/wificonf.c`: `main`, the window and widgets, callbacks, the scan thread.
- `programs/wificonf/wificonf_text.[ch]`: plain C, host-tested: list rows (`wc_rows` drops hidden SSIDs and merges duplicates, `wc_row_text`), status lines, scan and save-warning texts.
- `programs/wificonf/test/test_wificonf.c`: host tests (in `make test`).
- `programs/wm/wm_status.c` (`wm_wifi_items`), `wm_barparts.c`, `wm_start.c` (`start_open_app`): the WM side.
- `test/board/wificonf.t`: board smoke test.

## Behavior

- Fixed-size window "Wi-Fi", no menus. A 1 s `ui_timer` polls `ace_wifi_status` and updates the labels, the check box and what is enabled.
- One scan at start (when Wi-Fi is on) and on Scan: `ace_wifi_scan` blocks ~2 s, so it runs in a detached thread that writes the result to a pipe watched with `ui_watch_fd`. Errors show as the list's single row.
- Connect... (or Enter on a row): password input box for secured networks (8..63 bytes), then `ace_wifi_connect`; a wrong password shows later as the status's "Error:" line. Forget asks Yes/No. The "Wi-Fi on" box acts at once.
- Outside the WM: exit 1; any argument: usage, exit 2.

## Open

- Hidden networks are not listed (no "Other..." button); a scan hitting EBUSY is not retried; raise tracks only the copy the WM launched.
