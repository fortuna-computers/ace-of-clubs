# LuaSocket (task 8.13): /sys/tests/luasocket.lua on loopback (TCP, UDP, IPv6,
# timeouts, select, DNS without a network, socket.http against a second lua),
# and Ctrl-C-free checks of the module layout. No Wi-Fi needed.
% timeout 90

$ ls /sys/lualib
ace.d.tl
ace.so
argparse.lua
game.d.tl
game.so
ltn12.d.tl
ltn12.lua
lua55.d.tl
mbox.lua
mime
mime.d.tl
mime.lua
posix.d.tl
posix.so
socket
socket.d.tl
socket.lua
ssl
ssl.d.tl
ssl.lua
tl.lua
tl_build.lua
tl_refs.lua
tl_run.lua
tl_stdlib.luac
ui.d.tl
ui.so
$ ls /sys/lualib/socket
core.so
ftp.lua
headers.lua
http.d.tl
http.lua
smtp.lua
tp.lua
url.d.tl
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
