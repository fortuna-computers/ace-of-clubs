# Example: Wi-Fi

Look for networks, join one and wait for an address. Connecting does not block:
`ace_wifi_connect` saves the network and starts, and `ace_wifi_status` shows how
it goes (`connecting`, then `connected`, or an error such as "wrong password").
A scan takes about 2 seconds and fails with `EBUSY` while a connect is in
progress. See [ace/wifi.h](../ace/ace-wifi.md) and the
[`wifi`](../../user/apps/shell/wifi.md) command.

Usage: `wifijoin SSID [PASSWORD]`. With no arguments it only lists the networks.

## Example

C:

```c
#include <ace/wifi.h>
#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    ace_wifi_ap_t aps[ACE_WIFI_SCAN_MAX];
    int n = ace_wifi_scan(aps, ACE_WIFI_SCAN_MAX);
    if (n < 0) {
        fprintf(stderr, "scan: %s\n", strerror(errno));
        return 1;
    }
    for (int i = 0; i < n && i < ACE_WIFI_SCAN_MAX; i++)
        printf("%-32s %4d dBm  ch %2d  %s\n", aps[i].ssid, aps[i].rssi, aps[i].channel,
               aps[i].secured ? "secured" : "open");
    if (argc < 2)
        return 0;

    if (ace_wifi_connect(argv[1], argc > 2 ? argv[2] : NULL) < 0) {
        fprintf(stderr, "connect: %s\n", strerror(errno));
        return 1;
    }
    ace_wifi_status_t st;
    for (int i = 0; i < 20; i++) {
        sleep(1);
        ace_wifi_status(&st);
        if (st.state == ACE_WIFI_CONNECTED || st.last_error[0] != '\0')
            break;
    }
    if (st.state != ACE_WIFI_CONNECTED) {
        printf("not connected: %s\n", st.last_error[0] ? st.last_error : "no answer yet");
        return 1;
    }
    struct in_addr ip = { .s_addr = st.ip };
    printf("connected to %s, address %s\n", st.ssid, inet_ntoa(ip));
    return 0;
}
```

Lua:

```lua
local ace = require "ace"
local posix = require "posix"

for _, ap in ipairs(assert(ace.wifi_scan())) do
  print(string.format("%-32s %4d dBm  ch %2d  %s", ap.ssid, ap.rssi, ap.channel,
    ap.secured and "secured" or "open"))
end

local ssid, password = arg[1], arg[2]
if ssid then
  assert(ace.wifi_connect(ssid, password))
  local st
  for _ = 1, 20 do
    posix.sleep(1)
    st = ace.wifi_status()
    if st.state == "connected" or st.last_error ~= "" then break end
  end
  if st.state == "connected" then
    print("connected to " .. st.ssid .. ", address " .. st.ip)
  else
    print("not connected: " .. (st.last_error ~= "" and st.last_error or "no answer yet"))
  end
end
```
