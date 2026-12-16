# Lua ssl (task 8.17): the module layout and /sys/tests/luasec.lua on
# loopback (argument checks, the refused and failed handshakes, the
# handshake timeout, socket.http routed to ssl.https). Real handshakes are
# test_tls.py's. No Wi-Fi needed.
% timeout 60

$ ls /sys/lualib/ssl
core.so
https.d.tl
https.lua
$ lua /sys/tests/luasec.lua
~ \d+ passed, 0 failed
$ lua -e 'print(require("ssl")._VERSION)'
1.3.2
