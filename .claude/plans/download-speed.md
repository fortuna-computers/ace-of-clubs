# 16.56a Download speed: measurement

## Goal
Andre saw a ~1 MB download take ~30 s (~33 KB/s). Find where the time goes before
any fix: Wi-Fi, the TCP window, the client program, or the storage. This task only
measures; it ends with a results table and a report to Andre. The fixes (16.56b...)
are planned afterwards in a PLAN session from these numbers.

Developed with Andre at the board (he runs `ftpwin` by hand and confirms the setup).
Nothing in the code changes, apart from the throwaway build in step 6, which is
reverted. The only commit is this file with its Results filled in (do **not** delete
this plan file: the PLAN session that plans the fixes reads it, then deletes it).

## Decisions
- networking.md DECISIONS "Download speed: measure first (16.56)".
- Known facts (checked 2026-12-18):
  - `kernel/sdkconfig.defaults` sets no lwIP TCP window, mailbox or Wi-Fi RX buffer
    size: ESP-IDF defaults (TCP window ~5.7 KB). At ~10 ms LAN RTT that alone caps
    out at several hundred KB/s, so it does not explain 33 KB/s by itself.
  - Wi-Fi power save is off: `kernel/net/net_wifi.c:291` (`WIFI_PS_NONE`).
  - `sdk/ftp/ftp.c:29` reads data in 4 KB chunks (`CHUNK`); `fetch` writes each body
    chunk with `fwrite` (`programs/sh/fetch/fetch.c:140`) and redraws its meter per
    chunk (`on_body`, line ~226) unless `-s`.
  - Board tools: `time` (sbase, prints `real/user/sys` on stderr), `dd`, `nc`
    (`nc -l PORT`, `doc/user/apps/shell/nc.md`), `ftp -q` (no meter),
    `/sys/tests/ftpserv.lua PORT ROOT -once` (used by `test/board/ftp.t:14`).
  - The PC (the Raspberry Pi running Claude) has `python3` and `nc`; its `lua` is
    5.1 without luasocket, so `ftpserv.lua` does not run there: FTP is measured on
    the board's loopback only.

## Steps
Each measurement runs 3 times; record the median (and note any outlier). Convert
to KB/s (1 KB = 1024 bytes). PC_IP is the Pi's LAN address.

1. **Setup.** On the PC: `mkdir` a scratch folder (the session scratchpad), make
   `r1m.bin` (`head -c 1048576 /dev/urandom`) and `r4m.bin` (4 MB). Serve it with
   `python3 -m http.server 8000` there. On the board: Wi-Fi on, note the RSSI and
   channel from `wifi`; get `r1m.bin` to `/tmp` (`fetch -s -o /tmp/r1m.bin
   http://PC_IP:8000/r1m.bin`). Free memory before (`memwatch` or Settings) noted.
2. **PC baseline.** The Pi's own rate for the same file from another LAN machine
   or `curl -o /dev/null` from the Pi to a LAN host if one exists; else skip and
   say so.
3. **Storage alone.** On the board: `time dd if=/dev/zero of=/sd/ddtest bs=512
   count=2048`, then `bs=4096 count=256`, same to `/tmp/ddtest`. Remove the files.
4. **Raw TCP over Wi-Fi** (PC sends with `nc -l -p 9000 < r1m.bin`, or `nc -l
   9000` depending on the Pi's nc variant; check `nc -h`): on the board
   `time nc PC_IP 9000 > /dev/null`, then `> /tmp/x`, then `> /sd/x`. Repeat once
   with `r4m.bin` to `/dev/null` to see whether the rate holds.
5. **Loopback control** (no Wi-Fi): board `nc -l 9001 < /tmp/r1m.bin & sleep 1;
   time nc 127.0.0.1 9001 > /dev/null`.
6. **Larger TCP window (throwaway build).** Take the dev lock
   (`.claude/skills/dev/SKILL.md`). Add to `kernel/sdkconfig.defaults`:
   `CONFIG_LWIP_TCP_WND_DEFAULT=32768`, `CONFIG_LWIP_TCP_RECVMBOX_SIZE=32`,
   `CONFIG_LWIP_TCPIP_RECVMBOX_SIZE=64`, `CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM=64`,
   `CONFIG_ESP_WIFI_RX_BA_WIN=32` (check each name exists in ESP-IDF v6.1.1's
   Kconfig: `grep -r` under `$IDF_PATH/components/lwip` and `esp_wifi`; note any
   renamed). `sdkconfig` is generated: delete it or run `make` the way the build
   page says (`doc/internals/build.md`) so the defaults apply. Flash, rerun step 4
   (`/dev/null` and `/sd`), note internal RAM free. Then revert
   `sdkconfig.defaults`, rebuild, flash, release the lock. Not committed.
7. **Clients over Wi-Fi** (stock build):
   - `time fetch -s -o /dev/null http://PC_IP:8000/r1m.bin`, and with `-o /sd/x`;
     once without `-s` (meter on, to the UART terminal) to `/sd/x`.
   - gopher: PC `nc -l -p 9002 < r1m.bin` (it ignores the selector), board
     `time gopher -p gopher://PC_IP:9002/9/r1m.bin > /sd/x` (check
     `doc/user/apps/shell/gopher.md` for how it saves a binary; adapt).
   - HTTPS: `time fetch -s -o /dev/null https://...` for a ~1 MB public file
     (pick a stable one, e.g. a GitHub release asset or a kernel.org file; note
     the URL and the PC's own time for it with `curl`).
   - `git clone` of a small public GitHub repo (note its size): `time git clone
     https://github.com/... /sd/gitx`, and the PC's time for the same.
8. **FTP on loopback**: board `mkdir /tmp/ftproot; cp /tmp/r1m.bin /tmp/ftproot/`,
   `lua /sys/tests/ftpserv.lua 5400 /tmp/ftproot -once > /tmp/LOG & sleep 2;
   time ftp -q ftp://127.0.0.1:5400/r1m.bin /dev/null` (and to `/sd/x`).
   Compare with step 5.
9. **ftpwin by hand**: Andre downloads `r1m.bin` from the same loopback server in
   `ftpwin` with a stopwatch (to `/sd`).
10. **Upload** (comparison only): board `time nc PC_IP 9003 < /tmp/r1m.bin`, PC
    `nc -l -p 9003 > /dev/null`.
11. **Clean up** test files on `/sd` and `/tmp`. Fill in Results, commit
    (`Docs: 16.56a download speed measurements`), push, and report to Andre: the
    table, which layer costs most, and candidate fixes (not implemented).

## Results
(DEVELOP fills this in.)

| # | Path | Destination | Median time | KB/s | Notes |
|---|---|---|---|---|---|
| | | | | | |

RSSI / channel: . Internal RAM free before / with the larger window: .

## Tests
None: a measurement task, no code. The board battery is not needed (no code commit).

## doc/ pages
None now. The fix subtasks will update `doc/internals/networking.md` (buffer sizes)
and any client page whose behavior changes.

## Open
- Which fix(es): planned from the Results.
- Whether a lasting speed check is worth it after the fix (Andre chose no for now).
