# Plan: task 8.2, `wifi` command

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md` (section "Wi-Fi") and
`sdk/include/ace/wifi.h`; follow the steps; ask Andre before departing from
them. When done, delete this file in the same commit (decisions and open
questions go in the commit message, as usual) and mark 8.2 implemented in
`TASKS.md`.

Needs 8.1 (Wi-Fi, done). Independent of 8.8 (sockets). No kernel change:
a program on top of `<ace/wifi.h>`.

## Goal

`/sys/wifi`, the terminal front end for Wi-Fi: show the state and addresses
(it stands in for `ifconfig`, DECISIONS "netutils (8.4)"), scan, join a
network (picked from a list or named), turn the radio on/off, and forget the
saved network. A GUI version comes later in 9.3.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Password: prompted, argument optional.** `wifi connect SSID` asks
   `password: ` with echo off (empty line = open network);
   `wifi connect SSID PASS` takes it from the command line (scripts, the
   battery). The prompt is skipped when the network is known to be open
   (from the pick list, below).
2. **`connect` and `on` wait for the outcome**, with a timeout: poll
   `ace_wifi_status` until CONNECTED (print the address, exit 0), a give-up
   (IDLE with a `last_error`, e.g. wrong password: print it, exit 1), or
   20 s (`wifi: still trying in the background; see 'wifi'`, exit 1).
   Ctrl-C stops the waiting only; the kernel keeps trying (130).
3. **wifitest loses its manual modes** (`status`, `scan`, `connect`, `on`,
   `off`, `forget`); it keeps its automatic checks. `wifi.t` uses `wifi`
   for those lines instead.
4. **`wifi connect` with no SSID picks from a scan:** scan, print a
   numbered list, ask `network number: `, then the password if that
   network is secured. A hidden network (`""` SSID) is listed as
   `(hidden)` and cannot be picked (says to use `wifi connect SSID`).

## Design (Claude's choices; ask if one turns out wrong)

### Usage

```
wifi                      status (same as `wifi status`)
wifi status
wifi scan
wifi connect [SSID [PASS]]
wifi on
wifi off
wifi forget
```
Anything else: usage on stderr, exit 2. Errors: `wifi: <what>: <strerror>`,
exit 1. ENOENT from `connect`/`on`/`off` (setting not saved: no SD card) is
a warning (`wifi: warning: not saved, won't last a reboot (no SD card?)`),
not a failure: the radio did switch.

### Output

`wifi status` (the wifitest layout, plus hostname; addresses only when
connected; `last error` only when not empty):
```
state      connected
network    Home
hostname   ace-of-clubs
mac        24:6f:28:aa:bb:cc
signal     -52 dBm, channel 6
address    192.168.0.42
netmask    255.255.255.0
gateway    192.168.0.1
dns        192.168.0.1
```
`network` shows `(none)` when nothing is saved. `hostname` comes from
`ace_config_get("wifi.hostname")` (the kernel reads it only at boot, so
a changed setting shows here before it takes effect: say nothing about it).
State names: `off`, `idle`, `connecting`, `connected`.

`wifi scan` (strongest first, as the kernel sorts them; up to
`ACE_WIFI_SCAN_MAX`; a line `(N more not shown)` if the count is larger):
```
 1  -52 dBm  ch  6  secured  Home
 2  -70 dBm  ch 11  open     Cafe Guest
 3  -81 dBm  ch  1  secured  (hidden)
```
The same list, numbered the same way, is the pick list of `wifi connect`.
`EBUSY` from the scan is retried once after 1 s before failing (a connect
in progress refuses it). No networks: `no networks found`, exit 0.

`wifi connect` while waiting prints `connecting to Home...`, then
`connected: 192.168.0.42` or `wifi: wrong password` (the `last_error`).
`wifi on` with no saved network: `wifi: on (no network saved; use 'wifi
connect')`, exit 0, no waiting. `wifi off`, `wifi forget`: silent, exit 0.

### Reading the password and the number

- Password: if stdin is a terminal, save termios, clear `ECHO` (keep
  `ICANON` and `ISIG`), read a line, restore, print a newline. Not a
  terminal: read a line as is (no prompt). Strip the trailing newline;
  length checks are the kernel's (EINVAL → `wifi: password must be 8 to 63
  characters`). Ctrl-C during the prompt ends the process with echo still
  off; sh sets its own termios at every prompt, so that is fine (check it
  on the board).
- Number: a line, `1..n`; anything else, EOF, or empty →
  `wifi: no network chosen`, exit 1.
- Clear the password buffer (`memset`) after `ace_wifi_connect`.

### Files

- `programs/wifi/wifi.c` (picked up by `rom.cmake` automatically, like
  `i2c/`). One file, ~250 lines: one function per subcommand, a table
  `{name, function}` for dispatch, small helpers (`ip_text`, `state_name`,
  `read_line(prompt, echo)`, `wait_connected`). If it grows past ~350,
  split the prompt/termios helpers out.
- `programs/tests/wifitest/wifitest.c`: drop the manual modes; with any
  argument it prints `usage: wifitest` and exits 2.
- `programs/README`: add `wifi` to the list.

## Steps

1. `programs/wifi/wifi.c`: status, scan, on, off, forget. Build, flash,
   try with `kernel/tools/kshell-drive.sh`.
2. `connect` with SSID and PASS; the wait; then the password prompt and
   the pick list.
3. Trim wifitest's manual modes; update `wifi.t` (below).
4. Board: `BOARD_TEST_ARGS="wifi" make board-test`, then the manual
   checks with Andre, then the full battery before committing.
5. Docs in the same commit: `networking.md` (a "`wifi` command" paragraph;
   drop the manual modes from its Tests line), `COVERAGE.md` (`wifi.t`),
   STATUS's test-program list (wifitest's modes), DECISIONS "wifi command
   (8.2)" with the four decisions above.

## Tests

Board, `test/board/wifi.t` (no real network needed; keeps its save/restore
of `/sd/etc/system.conf`):
- `wifi` and `wifi status`: first line `state ...`, a `mac` line, a
  `hostname   ace-of-clubs` line;
- `wifi off`; `config get wifi.enabled` → `no`; `wifi` → `state      off`;
  `wifi scan` → error naming the scan, exit 1. No valid `wifi connect`
  in the battery: it would replace a real network saved on the bench
  board; only connects the kernel refuses before saving (EINVAL);
- `wifi on`; `config get wifi.enabled` → `yes`; state idle/connecting/
  connected;
- `wifi scan`: lines match `^\s*\d+\s+-?\d+ dBm` or `no networks found`;
- `wifi connect Net short` → the password-length message, exit 1;
- `wifi connect` with a pick from stdin: `echo 0 | wifi connect` → `no
  network chosen`, exit 1 (works with any scan result);
- `wifi bogus` → usage, exit 2; `/sys/tests/wifitest status` → exit 2;
- `wifi forget` is **not** in the battery for the same reason (the saved
  network lives in the driver's NVS, not in system.conf, so the battery
  can't put it back); it is a manual check.

Manual with Andre, on the real keyboard and network (also covers STATUS's
"not yet tried: joining a real network"):
- `wifi connect` → pick list → hidden password prompt (nothing echoed) →
  `connected: ...`; `wifi` shows all addresses;
- reboot: connects by itself; router off/on: reconnects;
- `wifi connect SSID wrongpass` → `wifi: wrong password`, exit 1;
- `wifi forget`, `wifi` → `network    (none)`; then reconnect;
- Ctrl-C at the password prompt: sh's prompt is back and echoes typing;
  Ctrl-C during the wait: 130, `wifi` later shows connected.

## Left open (record in OPEN_QUESTIONS when developed)

- **Timeout of 20 s** for the wait: a guess (DHCP on a slow router can
  take ~10 s). Adjust after the real-network try.
- **Password on the command line** stays visible in sh's history; no
  history filter. Accept it (the prompt is the safe way).
