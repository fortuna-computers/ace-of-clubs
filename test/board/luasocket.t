# LuaSocket (task 8.13): /sys/tests/luasocket.lua on loopback (TCP, UDP, IPv6,
# timeouts, select, DNS without a network, socket.http against a second lua),
# and Ctrl-C-free checks of the module layout. No Wi-Fi needed.
% timeout 90

$ ls /sys/lualib
ace.so
game.so
ltn12.lua
mbox.lua
mime
mime.lua
posix.so
socket
socket.lua
ssl
ssl.lua
ui.so
$ ls /sys/lualib/socket
core.so
ftp.lua
headers.lua
http.lua
smtp.lua
tp.lua
url.lua
$ ls /sys/lualib/mime
core.so
$ lua /sys/tests/luasocket.lua
~ \d+ passed, 0 failed
$ lua -e 'print(require("socket")._VERSION)'
LuaSocket 3.0.0
# a socket nobody closed is closed by the end of the process: the port can be bound again
$ lua -e 'a = require("socket").bind("127.0.0.1", 5071)'; lua -e 'print(require("socket").bind("127.0.0.1", 5071) ~= nil)'
true
