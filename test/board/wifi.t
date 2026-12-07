# Wi-Fi (task 8.1): wifitest (status, bad arguments, scan, off/on with the
# wifi.enabled setting), the built-in settings, and Lua's ace.wifi_*. Needs
# no password: connecting to a real network is tried by hand
# (`wifitest connect SSID PASS`). The card's /sd/etc/system.conf is saved
# first and put back at the end, as off/on write wifi.enabled there.
% timeout 30

$ lua -e 'local f = io.open("/sd/etc/system.conf") if f then io.open("/sd/tmp/bt/saved.conf", "w"):write(f:read("a")):close() f:close() print("saved") else print("none") end'
~ saved|none

# --- built-in settings
$ config get wifi.hostname
ace-of-clubs

# --- the C calls
$ /sys/tests/wifitest
...
~ wifitest: \d+ passed, 0 failed

# --- off survives in the setting; scan refused while off
$ /sys/tests/wifitest off; config get wifi.enabled
no
$ /sys/tests/wifitest status
state      off
...
$ /sys/tests/wifitest scan
wifitest: scan: Network interface is not configured
? 1
$ /sys/tests/wifitest on; config get wifi.enabled
yes
$ /sys/tests/wifitest status | head -n 1
~ state      (idle|connecting|connected)

# --- Lua
$ lua -e 'local s = require("ace").wifi_status() print(s.state, s.mac)'
~ (idle|connecting|connected)\s+[0-9a-f]{2}(:[0-9a-f]{2}){5}
$ lua -e 'local l, e = require("ace").wifi_scan() if l then print("networks", #l) else print(e) end'
~ networks\s+\d+|wifi_scan: Device or resource busy
$ lua -e 'print(require("ace").wifi_connect("net", "short"))'
~ nil\s+wifi_connect: Invalid argument\s+22
$ lua -e 'local a = require("ace") print(a.wifi_off(), a.wifi_status().state, a.wifi_on())'
~ true\s+off\s+true

# --- put the card's own file back
$ lua -e 'local f = io.open("/sd/tmp/bt/saved.conf") if f then io.open("/sd/etc/system.conf", "w"):write(f:read("a")):close() f:close() else os.remove("/sd/etc/system.conf") end print("restored")'
restored
