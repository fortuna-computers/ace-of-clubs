# 9.18c System monitor, public IP lookup

## Goal
The WM panel's `Public` line shows the board's public IP address, looked up over plain HTTP by a second WM thread. Needs 9.18b. Effort S.

## Decisions
See `modules/apps/gui.md` Decisions "System monitor (9.18) planned". What the code needs beyond it:

- Key `[wm] public_ip_url`, default `http://api.ipify.org/`; empty turns the lookup off (the line stays `Public -`). Only `http://host[:port]/path` is accepted. Anything else is logged once to stderr and treated as empty.
- Request: `GET <path> HTTP/1.0\r\nHost: <host>\r\nUser-Agent: ace-wm\r\n\r\n`; read up to 512 bytes; a 5 s timeout on connect and read (`SO_RCVTIMEO`/`SO_SNDTIMEO`).
- Accept only status 200 with a body that is a dotted quad, after trimming whitespace. Otherwise the result is "unknown" (`-`).
- When: the first lookup runs once Wi-Fi is connected (on the change from not connected to connected, seen on the 1 s tick), then every 10 min while connected. On disconnect the known IP is forgotten. A failure retries after 1 min.

## Steps
1. `programs/wm/wm_pubip_parse.c` / `.h`, plain C, host-tested: split the URL into host, port and path; build the request; parse the response (status line, headers, body → address or failure).
2. `programs/wm/wm_pubip.c`: one `pthread_create`d thread (exported: `sdk/symbols.txt:325`), sleeping on a condition variable or polling a flag every 1 s. `getaddrinfo`, `socket`, `connect`, send, recv (all exported, `sdk/symbols.txt:422-440`). The result goes under a mutex into a 16-byte string. The main tick (9.18b's) asks for a lookup (`wm_pubip_request()`) and reads the result (`wm_pubip_get(char out[16])`). The thread never draws or touches the card. On WM exit, set a stop flag. Process exit ends the thread anyway; a blocked connect is cut by the timeout.
3. Hook into `wm_monitor.c`: the connect edge → request; the 10 min / 1 min timers; the `Public` line redraws when the value changes.
4. Key read with the theme (`wm reload` re-reads it; a changed URL triggers a new lookup).
5. Tests (below).
6. Docs: `doc/user/apps/gui/wm.md` (where the public IP comes from, how often, and how to turn it off: the panel sends traffic to an outside server), `doc/user/configuration.md` (the key). Code map in `modules/apps/gui.md`.

## Tests
- Host (`programs/wm/test/test_wm_pubip.c`):
  - URL: `http://api.ipify.org/` → host `api.ipify.org`, port 80, path `/`; `http://h:8080` → path `/`; `https://x/`, `ftp://x`, `http://` and an empty string → refused.
  - Response: `HTTP/1.1 200 OK\r\n...\r\n\r\n203.0.113.5\n` → `203.0.113.5`; a 404 → failure; a 200 with an HTML body → failure; `256.1.1.1`, `1.2.3`, `1.2.3.4.5`, an empty body, no header end → failure; a response with `\n` line ends only → accepted.
- Board: `test/board/wm.t`: with Wi-Fi connected (as `wifi.t` arranges, or skip when not connected), check that the WM's stderr has no lookup error. If the WM can't show the value in text, check it by hand instead, and add it to COVERAGE "Checks by hand" (the `Public` line shows an address within ~10 s of connecting).
- `make test`; board `make board-test BOARD_TEST_ARGS="wm"`.

## Open
- Nothing.
