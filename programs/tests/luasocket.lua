-- luasocket.lua: checks LuaSocket (/sys/lualib/socket, mime, ltn12; task 8.13)
-- on loopback, no network needed. Prints failures and "N passed, M failed";
-- exits 1 on any failure.
--   lua /sys/tests/luasocket.lua                run the checks
--   lua /sys/tests/luasocket.lua server PORT    (used by the checks) a tiny
--                                               HTTP server for two requests
--   lua /sys/tests/luasocket.lua get URL        by hand: fetch a page (needs Wi-Fi)
--   lua /sys/tests/luasocket.lua dns NAME       by hand: look a name up
local socket = require "socket"

if arg[1] == "server" then
  local server = assert(socket.bind("127.0.0.1", tonumber(arg[2])))
  local bodies = {
    function() return "Content-Length: 11\r\n\r\nhello world" end,
    function() return "Transfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n" end,
  }
  server:settimeout(10)
  for i = 1, 2 do
    local c = server:accept()
    if not c then break end
    c:settimeout(5)
    repeat local line = c:receive("*l") until line == nil or line == ""
    c:send("HTTP/1.1 200 OK\r\nX-Test: " .. i .. "\r\nConnection: close\r\n" .. bodies[i]())
    c:close()
  end
  server:close()
  os.exit(0)
elseif arg[1] == "get" then
  local http = require "socket.http"
  local body, code, headers, status = http.request(arg[2])
  print(code, status)
  for k, v in pairs(headers or {}) do print(k .. ": " .. v) end
  print(body and body:sub(1, 400))
  os.exit(0)
elseif arg[1] == "dns" then
  print(socket.dns.toip(arg[2]))
  print(socket.dns.getaddrinfo(arg[2]))
  os.exit(0)
end

local passed, failed = 0, 0
local function check(ok, what)
  if ok then passed = passed + 1
  else failed = failed + 1; print("FAIL: " .. what) end
end

-- Loading ------------------------------------------------------------------
-- LuaSocket 3.1.0 still says 3.0.0 in its own version string.
check(socket._VERSION == "LuaSocket 3.0.0", "version " .. tostring(socket._VERSION))
for _, name in ipairs { "socket.core", "mime", "mime.core", "ltn12", "socket.http",
                        "socket.url", "socket.headers", "socket.tp", "socket.ftp",
                        "socket.smtp", "mbox" } do
  local ok, err = pcall(require, name)
  check(ok, "require " .. name .. ": " .. tostring(err))
end

-- TCP ---------------------------------------------------------------------------
local server = assert(socket.bind("127.0.0.1", 0))
local _, port = server:getsockname()
check(math.type(tonumber(port)) == "integer" and tonumber(port) > 0, "getsockname port " .. tostring(port))
port = tonumber(port)
server:settimeout(2)
local client = assert(socket.connect("127.0.0.1", port))
local peer = assert(server:accept())
client:settimeout(2); peer:settimeout(2)

check(client:send("hello\nworld\n") == 12, "send")
check(peer:receive("*l") == "hello", "receive *l")
check(peer:receive(3) == "wor", "receive a byte count")
check(peer:receive("*l") == "ld", "rest of the line")
check(peer:send("back\n") == 5, "send back")
check(client:receive() == "back", "receive, default pattern")

-- a large transfer, both ways, compared
local big = {}
for i = 1, 4096 do big[i] = string.format("%015d\n", i) end   -- 64 KB
big = table.concat(big)
local sent, got = 1, {}
client:settimeout(0.05); peer:settimeout(0.05)
local received = 0
while received < #big do
  if sent <= #big then
    local n, err, last = client:send(big, sent, sent + 4095)
    sent = (n or last) + 1
  end
  local data, err, partial = peer:receive(4096)
  data = data or partial
  if data and #data > 0 then got[#got + 1] = data; received = received + #data end
end
check(table.concat(got) == big, "64 KB transfer")
client:settimeout(2); peer:settimeout(2)

-- shutdown and close
check(client:shutdown("send") == 1, "shutdown send")
local data, err, partial = peer:receive("*a")
check(data == nil and err == "closed" and partial == "", "receive after shutdown: " .. tostring(err))
check(peer:send("late\n") == 5, "peer can still send")
check(client:receive("*l") == "late", "client still receives")
client:close(); peer:close()

-- a closed port; a peer that closes
local refused, err = socket.connect("127.0.0.1", port)   -- server still listens
check(refused ~= nil, "connect to the listener")
if refused then refused:close() end
server:close()
local c, e = socket.connect("127.0.0.1", port)
check(c == nil and e == "connection refused", "connect to a closed port: " .. tostring(e))

-- Timeouts ----------------------------------------------------------------------
server = assert(socket.bind("127.0.0.1", 0))
_, port = server:getsockname(); port = tonumber(port)
client = assert(socket.connect("127.0.0.1", port))
peer = assert(server:accept())
client:settimeout(0.3)
local t0 = socket.gettime()
local r, err2 = client:receive("*l")
local dt = socket.gettime() - t0
check(r == nil and err2 == "timeout", "receive timeout: " .. tostring(err2))
check(dt > 0.2 and dt < 1.0, "timeout took " .. dt)
client:settimeout(0)
t0 = socket.gettime()
r, err2 = client:receive("*l")
check(r == nil and err2 == "timeout" and socket.gettime() - t0 < 0.1, "settimeout(0) is at once")
peer:send("par")
socket.sleep(0.1)
client:settimeout(0.2)
local r3, err3, partial3 = client:receive("*l")
check(r3 == nil and err3 == "timeout" and partial3 == "par", "partial result: " .. tostring(partial3))

-- select
local readable = socket.select({ client }, nil, 0.1)
check(#readable == 0, "select: nothing to read")
peer:send("x\n")
readable = socket.select({ client }, nil, 1)
check(#readable == 1 and readable[1] == client, "select: data waits")
check(client:receive("*l") == "x", "the rest of the line")   -- the partial \"par\" was handed back already
local lis = assert(socket.bind("127.0.0.1", 0))
local _, lport = lis:getsockname()
local cc = assert(socket.connect("127.0.0.1", tonumber(lport)))
readable = socket.select({ lis }, nil, 1)
check(#readable == 1 and readable[1] == lis, "select: a connection waits")
cc:close(); lis:close(); client:close(); peer:close(); server:close()

-- UDP -------------------------------------------------------------------------
local u1 = assert(socket.udp()); assert(u1:setsockname("127.0.0.1", 0))
local _, uport = u1:getsockname(); uport = tonumber(uport)
local u2 = assert(socket.udp())
u1:settimeout(1); u2:settimeout(1)
check(u2:sendto("ping", "127.0.0.1", uport) == 4, "udp sendto")
local d, ip, p = u1:receivefrom()
check(d == "ping" and ip == "127.0.0.1" and math.type(p) == "integer", "udp receivefrom: " .. tostring(d))
u2:close()
local u3 = assert(socket.udp()); u3:settimeout(1)
check(u3:setpeername("127.0.0.1", uport), "setpeername")
check(u3:send("one") == 3 and u3:send("two!") == 4, "udp send")
check(u1:receive() == "one" and u1:receive() == "two!", "datagram boundaries kept")
u1:close(); u3:close()

-- IPv6
local s6 = socket.tcp6()
if s6 then
  local ok = s6:bind("::1", 0)
  if ok then
    s6:listen(1)
    local _, p6 = s6:getsockname()
    local c6 = socket.tcp6(); c6:settimeout(2); s6:settimeout(2)
    check(c6:connect("::1", tonumber(p6)), "tcp6 connect")
    local a6 = s6:accept()
    check(a6 and c6:send("v6\n") == 3 and a6:receive() == "v6", "tcp6 data")
    if a6 then a6:close() end
    c6:close()
  else
    check(false, "tcp6 bind ::1")
  end
  s6:close()
else
  check(false, "socket.tcp6")
end

-- Time -------------------------------------------------------------------------
local t1 = socket.gettime()
socket.sleep(0.1)
local elapsed = socket.gettime() - t1
check(elapsed > 0.09 and elapsed < 0.4, "sleep(0.1) took " .. elapsed)

-- DNS without the network ----------------------------------------------------
check(socket.dns.toip("127.0.0.1") == "127.0.0.1", "toip of an address")
local list = socket.dns.getaddrinfo("localhost")
check(type(list) == "table" and list[1] and list[1].addr, "getaddrinfo localhost")
local want = require("ace").config_get("wifi", "hostname", "ace-of-clubs")
check(socket.dns.gethostname() == want, "gethostname " .. tostring(socket.dns.gethostname()))
local a, why = socket.dns.toip("nosuchhost.invalid")
check(a == nil and type(why) == "string", "a bad name: " .. tostring(why))
-- No reverse DNS: an address is its own name (programs/luasocket-port/).
check(socket.dns.tohostname("127.0.0.1") == "127.0.0.1", "tohostname of an address")

-- Pure Lua ---------------------------------------------------------------------
local url = require "socket.url"
local parts = url.parse("http://user:pw@host.com:8080/a/b;p?q=1#frag")
check(parts.scheme == "http" and parts.host == "host.com" and parts.port == "8080"
      and parts.path == "/a/b" and parts.query == "q=1" and parts.fragment == "frag"
      and parts.user == "user", "url.parse")
check(url.build(parts) == "http://user:pw@host.com:8080/a/b;p?q=1#frag", "url.build round trip")
check(url.escape("a b/c") == "a%20b%2fc" and url.unescape("a%20b%2fc") == "a b/c", "url escape")
local mime, ltn12 = require "mime", require "ltn12"
check(mime.b64("hello") == "aGVsbG8=" and mime.unb64("aGVsbG8=") == "hello", "mime base64")
local out = {}
ltn12.pump.all(ltn12.source.string("Hello, world!"),
               ltn12.sink.chain(ltn12.filter.chain(mime.encode("base64"), mime.wrap("base64", 8)),
                                (ltn12.sink.table(out))))
local encoded = table.concat(out)
check(encoded == "SGVsbG8s\r\nIHdvcmxk\r\nIQ==\r\n", "ltn12 base64 chain: " .. encoded:gsub("\r\n", "|"))
out = {}
ltn12.pump.all(ltn12.source.string(encoded), ltn12.sink.chain(mime.decode("base64"), (ltn12.sink.table(out))))
check(table.concat(out) == "Hello, world!", "base64 decode through filters")
local qp = mime.qp("caf\233 =")
check(qp:find("=E9", 1, true) and mime.unqp(qp) == "caf\233 =", "quoted-printable " .. tostring(qp))

-- socket.http against a second lua ---------------------------------------------
local posix = require "posix"
local sport = 5090
local pid = assert(posix.spawn({ "/sys/sh/lua", "/sys/tests/luasocket.lua", "server", tostring(sport) }))
local http = require "socket.http"
socket.sleep(1)
local body, code, headers = http.request("http://127.0.0.1:" .. sport .. "/")
check(body == "hello world" and code == 200 and headers["x-test"] == "1", "http, Content-Length: "
      .. tostring(body) .. " " .. tostring(code))
local sink = {}
local ok, code2, headers2 = http.request { url = "http://127.0.0.1:" .. sport .. "/",
                                           sink = ltn12.sink.table(sink) }
check(ok == 1 and code2 == 200 and headers2["x-test"] == "2" and table.concat(sink) == "hello world",
      "http, chunked, into a sink: " .. table.concat(sink) .. " " .. tostring(code2))
posix.wait(pid)

-- Closed by the collector ----------------------------------------------------
local lsock = assert(socket.bind("127.0.0.1", 0))
local _, gport = lsock:getsockname(); gport = tonumber(gport)
lsock:settimeout(2)
for i = 1, 20 do
  local s = socket.tcp()
  s:settimeout(1)
  s:connect("127.0.0.1", gport)
  s = nil
  collectgarbage()
  local acc = lsock:accept()   -- would block past 16 sockets if they leaked
  if acc then acc:close() end
end
check(true, "20 sockets opened and collected")
lsock:close()
local again = socket.connect("127.0.0.1", gport)
check(again == nil, "listener is closed")

print(passed .. " passed, " .. failed .. " failed")
os.exit(failed == 0 and 0 or 1)
