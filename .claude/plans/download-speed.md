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
Measured 2026-12-18 with a stock build, test mode on (so no WM), the PC at 192.168.4.30.
Timed from the debug log's `proc: N x started/ended` stamps (no `time` or `dd` on the
board). Files live on `/sd`: `/tmp` is a small RAM drive that fills at ~1 MB (the
plan's `/tmp/r1m.bin` truncated at 1029120 bytes). 1 MB = 1048576 bytes; KB/s = 1024 B/s.

| # | Path | Destination | Median time | KB/s | Notes |
|---|---|---|---|---|---|
| 3 | `cat /sd/r1m.bin` (storage read) | /dev/null | 2.09 s | 490 | steady (3 runs) |
| 3 | `cp` sd to sd | /sd | 7.9 s | 130 | 7.9-8.6 s |
| 4 | `nc` PC to board, raw TCP over Wi-Fi | /dev/null | 2.42 s | 420 | 3 runs 2.42-2.60 s |
| 4 | same, 4 MB | /dev/null | 14.9 s | 275 | one run: the rate does not hold |
| 4 | `nc` | /sd | 7.1 s | 145 | 6.9-7.2 s |
| 5 | `nc` loopback (127.0.0.1), source on /sd | /dev/null | 4.1 s | 250 | bounded by the SD read (2.1 s) |
| 7 | `fetch -s` HTTP | /dev/null | 2.28 s | 450 | 2.24-2.36 s |
| 7 | `fetch -s` HTTP | /sd | 3.9 s | 262 | 3.83-5.0 s |
| 7 | `fetch` HTTP, meter on (UART) | /sd | 4.3 s | 238 | 3.8-4.7 s: the meter costs little |
| 7 | `gopher -p` | /sd | 6.6 s | 155 | 5.5 and 7.7 s |
| 7 | `fetch -s` HTTPS (raw.githubusercontent MAINTAINERS, 935 KB) | /dev/null | 4.5 s | 207 | PC curl: 0.39 s |
| 7 | same | /sd | 5.9 s | 155 | |
| 7 | `git clone` github.com/rxi/log.c | /sd | 7.2 s | - | one run, a tiny repo: dominated by the TLS and protocol round trips |
| 8 | `ftp -q` loopback (`ftpserv.lua`, root on /sd) | /dev/null | 3.7 s | 275 | |
| 8 | same | /sd | 5.0 s | 205 | 5.03 and 5.03 s |
| 10 | `nc` upload board to PC | - | 4.4 s | 233 | from /sd |
| 9 | `ftpwin` by hand (WM running, loopback `ftpserv.lua`, root on /sd) | /sd | ~5 s (Andre, stopwatch, one run) | ~205 | same as the CLI `ftp` on loopback: the GUI adds no visible cost |

RSSI / channel: -35 to -40 dBm, channel 11 (strong). Ping RTT to the PC: 10.5 ms
(min 10.3, max 10.8); the first ping after boot took 77 ms and one of two was lost.
Internal RAM free before / with the larger window: not measured (step 6 not done).

### Reading
- **The 33 KB/s (1 MB in ~30 s) did not reproduce**: every CLI path ran at 130-450 KB/s
  and `ftpwin` (step 9) took ~5 s for 1 MB, as the CLI does. The slow case Andre saw
  needs another cause: a different server or network path (internet, a slow PC),
  a larger or fragmented file, or a longer transfer (the 4 MB `nc` run dropped to
  275 KB/s). Ask Andre which download it was.
- **Network ceiling ~420 KB/s** (`nc`/`fetch` to /dev/null). With the default TCP
  window (~5.7 KB) and RTT 10.5 ms the window-limited rate is ~540 KB/s, so the
  window is the likely cap, not the radio. Step 6 (bigger window) would confirm it.
- **Storage costs the next most**: SD read 490 KB/s; writing from the network costs
  1.6 s more for `fetch` (4 KB-ish chunks) and 4.7 s more for `nc` (smaller writes):
  the write path (FatFs, chunk size, `nc`'s buffer) is slow, SD sd-to-sd 130 KB/s.
- HTTPS is about half of HTTP (mbedTLS on one core).
- The 4 MB `nc` run (275 KB/s) was slower than the 1 MB runs: the rate may drop on a
  long transfer (one sample).
- Bugs seen: (1) after several `time` failures and a leaked background `nc`, `sh`
  printed `sh: /dev/null: File descriptor value too large` for every redirect until
  a reboot (an fd leak in `sh` or the kernel; cause not found). (2) `fetch -s` hides
  its error message (exit 1, nothing printed) when the destination is full.
  (3) `time` and `dd` are not on the board (the plan assumed sbase `time`).

## Tests
None: a measurement task, no code. The board battery is not needed (no code commit).

## doc/ pages
None now. The fix subtasks will update `doc/internals/networking.md` (buffer sizes)
and any client page whose behavior changes.

## Open
- Which fix(es): planned from the Results.
- Whether a lasting speed check is worth it after the fix (Andre chose no for now).
