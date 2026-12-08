# Plan: Wi-Fi config app, started from the Wi-Fi icon (task 9.4a)

## Goal

A GUI program, `/sys/wificonf`, the window version of 8.2's `wifi`: status,
scan, pick a network, password, on/off, forget. It is opened only from the
WM's Wi-Fi drop-down, whose info lines get a separator and a **Configure...**
item. It is **not** in the Start menu (`start.menu` unchanged).

## Decisions (Andre, 2026-12-08)

- C with the widget library (`sdk/ui/`), not Lua (the Lua binding 9.2.14a
  isn't built yet).
- Program name `/sys/wificonf` (`wifi` is the CLI). The WM launches it by
  that fixed path (a constant in the WM; no config key). Task 1.7 (program
  folders) may move it later and update the constant.
- Picking Configure... while the WM's own launched copy still runs raises
  its window (`win_activate`, which also restores a minimized one) instead
  of starting a second copy.
- One window, as in this mockup (sizes and exact layout are the developer's):

```
+- Wi-Fi --------------------------+
| Status: Connected to HomeNet     |
| IP 192.168.1.20   Signal -52 dBm |
| MAC 24:0a:c4:12:34:56            |
| [x] Wi-Fi on        [Forget]     |
| +- Networks -------------------+ |
| | HomeNet          * -52  ch 6 | |
| | Cafe_Free          -71  ch 1 | |
| | Neighbor         * -80  ch11 | |
| +------------------------------+ |
|      [Scan]        [Connect...]  |
+----------------------------------+
```

- The scan (`ace_wifi_scan`, blocks ~2 s) runs in a thread; the window stays
  live and shows "Scanning..."; the result comes back through a pipe watched
  with `ui_watch_fd`. One scan when the app opens, then on the Scan button.
- Hidden networks (empty SSID) are left out of the list; joining one stays
  with the `wifi` CLI for now (OPEN_QUESTIONS).
- Forget asks Yes/No first; the "Wi-Fi on" check box acts at once.
- The Wi-Fi drop-down does **not** get a MAC line (the app shows the MAC).
- Tests: host tests for the plain logic, a board smoke test `wificonf.t`;
  Configure..., the raise and real connects are checked by hand.

## The WM side (programs/wm/)

1. `wm_status.h/.c`: a plain-C builder for the whole Wi-Fi drop-down, so it
   is host-testable:
   `int wm_wifi_items(const ace_wifi_status_t *st, char lines[WM_WIFI_LINES][WM_WIFI_LINE_MAX], wm_menu_item *items, int max);`
   giving the title "Wi-Fi" (depth 0), the info lines from `wm_wifi_lines`
   (depth 1, disabled, as now), a separator (depth 1, `WM_MENU_SEPARATOR`)
   and "Configure..." (depth 1, id `WM_WIFI_CONFIGURE` = 1, enabled).
   Returns the item count. (Name and signature are the developer's to
   adjust; the point is the item list is built in wm_status.c.)
2. `wm_barparts.c`: `wifi_menu()` uses it (through `parts_menu_of`) instead of
   `info_menu`; `info_menu` stays for the clock. `parts_pick`: for
   `PART_WIFI` and id `WM_WIFI_CONFIGURE`, call `start_open_app(WM_WIFI_APP)`.
3. `wm_start.c`: `launch()` returns the new pid (or -1). New
   `void start_open_app(const char *path)`, declared in `wm.h` next to
   `start_pick`: keeps the pid it last launched for `path` (one slot is
   enough: only the Wi-Fi app uses it; a small table only if a second app
   comes); after `start_reap()`, if that pid is still in `launched[]`, find
   its client (`wm_clients[i].pid`) and its first normal root window
   (`used`, not `popup`, `owner_id == 0`, owned by that client) and
   `win_activate` it; no window yet (still starting) → log
   `wm: <path> is starting` and do nothing. Otherwise `launch(path)` and
   remember the pid. Errors show the usual "Couldn't start" dialog.
   `#define WM_WIFI_APP "/sys/wificonf"` in `wm.h`.
4. The drop-down's lines are rebuilt when the title opens (as now); the
   separator and Configure... are always there, also when Wi-Fi is off or
   failed to start (the app then shows the error).

## The app (programs/wificonf/)

Files:
- `wificonf.c`: `main`, the window and widgets, callbacks, the scan thread.
- `wificonf_text.h`, `wificonf_text.c`: plain C, no ui calls (host-tested):
  - `int wc_rows(const ace_wifi_ap_t *aps, int n, ace_wifi_ap_t *out, int max)`:
    drop empty SSIDs, merge duplicates (same SSID from several access
    points: keep the strongest), keep strongest-first order; returns count.
  - `void wc_row_text(const ace_wifi_ap_t *ap, char *buf, size_t size)`:
    SSID, `*` when secured, signal in dBm, channel (as the mockup). An SSID
    too long for the row is cut (the list box clips anyway; keep the
    numbers visible: SSID padded/cut to a fixed width, provisional 20).
  - `int wc_status_lines(const ace_wifi_status_t *st, char lines[4][48])`:
    "Status: Connected to X" / "Status: Connecting to X..." / "Status: Off"
    / "Status: Idle" ("Status: Idle, no network saved" when ssid is "");
    when connected "IP a.b.c.d   Signal -52 dBm"; always "MAC
    xx:xx:xx:xx:xx:xx" (lowercase hex); "Error: <last_error>" when set.
  - `const char *wc_scan_error(int err)`: the list's single placeholder row
    for a failed scan: ENETDOWN "Wi-Fi is off", EBUSY "Busy connecting;
    press Scan again", ETIMEDOUT "No answer from the radio", ENODEV "No
    Wi-Fi on this board", others `strerror`. Zero networks: "No networks
    found".
  - `const char *wc_save_warning(int err)`: after connect/on/off failing
    with ENOENT "...but it won't last a reboot (no SD card)", EIO "...but
    the setting couldn't be saved"; NULL for other errors (shown as
    "Couldn't <verb>: strerror").
- `test/test_wificonf.c`: host tests (below), wired into `kernel/Makefile`'s
  `test` target like `test_wm_start` (needs `sdk/include` for `ace/wifi.h`).
- `kernel/main/rom.cmake`: `set(program_sources_wificonf ${ACE_UI})`.

Behavior:
- Window titled "Wi-Fi", fixed size (not resizable). Close box ends the
  program. No menus (provisional).
- Status: a repeating 1 s `ui_timer` calls `ace_wifi_status` and updates
  the labels (only when their text changed), the check box (`ui_check_set`,
  silent), and what is enabled: Forget only when a network is saved; Scan
  and Connect... only when Wi-Fi is on and no scan is running; Connect...
  also needs a selected real row. `ace_wifi_status` failing (ENODEV):
  "Status: No Wi-Fi on this board", everything disabled.
- Scan: one `pipe()` made at start and watched with `ui_watch_fd`. Scan
  button (or the start-up scan, only when Wi-Fi is on): disable Scan, list
  cleared to a "Scanning..." placeholder, start a detached `pthread` that
  calls `ace_wifi_scan(buf, ACE_WIFI_SCAN_MAX)` into a static buffer and
  writes an `int` (count, or `-errno`) to the pipe. The watch callback
  reads it, fills the list through `wc_rows`/`wc_row_text` (list data =
  row index; placeholders have data -1 and never enable Connect), and
  re-enables Scan. Only one scan at a time (a flag).
- Connect... (button, or `UI_ACTIVATE` on a row: Enter, and double-click
  once 9.2.15a is in): secured → input box with `UI_IB_PASSWORD`, prompt
  "Password for <ssid>:"; Cancel → nothing. A password outside 8..63 bytes
  → message box "A password has 8 to 63 characters." and nothing else.
  Open network → connect without asking. Then `ace_wifi_connect`. Failure:
  message box (`wc_save_warning` text, or "Couldn't connect: ..."). A wrong
  password shows later, through the status's "Error:" line.
- Wi-Fi on check box (`UI_CHANGED`): `ace_wifi_on`/`ace_wifi_off`; failure
  → message box as above, and the next status tick puts the box back to
  the real state. Turning it on doesn't scan by itself (connecting makes a
  scan EBUSY); the user presses Scan.
- Forget: message box Yes/No "Forget <ssid>? The board won't join it
  again by itself."; Yes → `ace_wifi_forget`; failure → message box.
- Run outside the WM: `wificonf: can't reach the window manager: ...` on
  stderr, exit 1 (as `term`). Any argument: `usage: wificonf`, exit 2.

## Steps

1. WM: `wm_wifi_items` in `wm_status.c` + its host tests in
   `programs/wm/test/test_wm_start.c`; use it in `wm_barparts.c`.
2. WM: `launch()` returns the pid; `start_open_app`; `parts_pick` handles
   Configure....
3. `programs/wificonf/wificonf_text.[ch]` + `test/test_wificonf.c`, wired
   into `make test`.
4. `programs/wificonf/wificonf.c`, `rom.cmake` line.
5. `test/board/wificonf.t` (below); run it and `wm.t`, `ui.t` with
   `BOARD_TEST_ARGS="wificonf wm ui" make board-test`, plus `make test`.
6. `.claude/modules/apps/wificonf.md`: short module file with a Code map
   (file -> one-line purpose) and the behavior above in a few lines; add it
   to `design.md`'s module index. Add the WM change to `gui.md`'s Code map
   lines for `wm_status.c`/`wm_start.c` if their purpose line changes.
   `.claude/COVERAGE.md`: an entry for `wificonf.t`. (DEVELOP's doc
   exception for module files; the rest is for /wrapup.)
7. Delete this plan in the same commit; the commit message carries
   `Decisions:` and `Open questions:`.

## Tests

Host (`make test`):
- `wm_wifi_items`: connected, off, no network saved, with last_error:
  item count, title first, the separator then "Configure..." last with id
  `WM_WIFI_CONFIGURE` and not disabled, info lines disabled; the whole set
  encodes and parses (`wm_menu_encode` + `wm_menu_parse`).
- `wc_rows`: empty SSIDs dropped; duplicates merged keeping the strongest
  (and its secured/channel); order kept; `max` respected; n = 0.
- `wc_row_text`: secured and open; a 32-byte SSID (cut, numbers still
  there); a 1-byte SSID; channel 1 and 13.
- `wc_status_lines`: each state; connected shows IP and signal; MAC
  format (leading zeros, lowercase); last_error line only when set; idle
  with and without a saved network.
- `wc_scan_error`, `wc_save_warning`: each errno listed, and an unknown one.

Board (`test/board/wificonf.t`, `% needs card`, like `term.t`):
- `wificonf x; echo $?` → usage, 2.
- `wificonf` with no WM → "can't reach the window manager", status 1.
- Start the WM by Lua with its log in `wm.log` (copy `term.t`'s line).
- Spawn `/sys/wificonf` by Lua, sleep ~3 s (covers the start-up scan),
  `wm list` shows a window titled `"Wi-Fi"` (regex on the window line);
  kill it (15), `wm list` shows no windows.
- Stop the WM; `grep -ci 'refused\|error' wm.log` → 0.
- `/sys/tests/winsize` answers (card back in terminal mode).

By hand (add to STATUS's "Ask Andre to try by hand" via /wrapup): the
Wi-Fi drop-down's separator and Configure...; Configure... twice raises the
same window (also when minimized); scan list; connect to a secured network
(right and wrong password), an open one; Wi-Fi off/on from the check box and
the bar's fan following; Forget with Yes and No.

## Open (provisional, record in OPEN_QUESTIONS)

- Hidden networks: not listed, no "Other..." button yet.
- A scan that finds the radio busy (EBUSY while connecting) is not retried
  by itself; the placeholder asks to press Scan again.
- No menus in the app; fixed window size; status polled every 1 s.
- Raise only tracks the copy the WM launched: a `wificonf` started from a
  shell is not found, and Configure... starts another copy.
