# The `socket` module (LuaSocket)

Lua's network programming is [LuaSocket](https://lunarmodules.github.io/luasocket/)
3.1.0 (MIT licence), ported on top of the BSD sockets of
[sys/socket.h](../posix/socket.md). It is installed in the standard layout
under `/sys/lualib/`: `socket/core.so`, `mime/core.so` and LuaSocket's own Lua
modules (`socket.http`, `socket.url`, `socket.ftp`, `socket.smtp`, `ltn12`,
`mime`...). Its documentation applies; this page lists what differs. (Its
version string still says "LuaSocket 3.0.0".)

Teal: `/sys/lualib/socket.d.tl` and `socket/http.d.tl`, `socket/url.d.tl`, `ltn12.d.tl`, `mime.d.tl` declare this module (see [`tl`](../../user/apps/posix/tl.md)).

```lua fragment
local socket = require "socket"
local http = require "socket.http"
```

Wi-Fi must be connected for anything beyond the loopback address
([Wi-Fi and network](../../user/network.md)).

## What differs

- **Name lookup.** There is no reverse DNS. `socket.dns.toip` of a numeric
  IPv4 address works (it returns the address), and `socket.dns.tohostname`
  returns the address text.
- **IPv6.** The option numbers exist, but setting most IPv6 options fails with
  `ENOPROTOOPT`.
- **Refused connections.** lwIP reports a refused connection as a reset; the
  port maps it to `connection refused`, as LuaSocket expects.
- **Sleeping.** `socket.sleep` can be stopped with Ctrl-C.
- **HTTPS.** Use the [`ssl` module](lua-ssl.md): `ssl.https` works with
  `socket.http`.

## Example

```lua
local socket = require "socket"

local tcp = assert(socket.tcp())
tcp:settimeout(5)
assert(tcp:connect("example.com", 80))
tcp:send("HEAD / HTTP/1.0\r\nHost: example.com\r\n\r\n")
print(tcp:receive("*l"))
tcp:close()
```

A test of the module that shows every part in use is
`/sys/tests/luasocket.lua`.
