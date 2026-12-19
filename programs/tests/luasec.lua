-- luasec.lua: checks the Lua `ssl` module (/sys/lualib/ssl*; task 8.17) on
-- loopback, no network needed. Prints failures and "N passed, M failed";
-- exits 1 on any failure. Real handshakes are test_tls.py's.
--   lua /sd/tests/luasec.lua                run the checks
--   lua /sd/tests/luasec.lua server PORT    (used by the checks) a plain-text
--                                            server: says an HTTP line, closes; twice
--   lua /sd/tests/luasec.lua get URL [CAFILE]   by hand / test_tls.py: fetch a
--                                            page over TLS and print the session
local socket = require "socket"

if arg[1] == "server" then
  local server = assert(socket.bind("127.0.0.1", tonumber(arg[2])))
  server:settimeout(10)
  for _ = 1, 2 do
    local c = server:accept()
    if not c then break end
    c:send("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n")
    socket.sleep(0.3)
    c:close()
  end
  server:close()
  os.exit(0)
elseif arg[1] == "get" then
  local https = require "ssl.https"
  local req = { url = arg[2], cafile = arg[3] }
  local sink = {}
  req.sink = require("ltn12").sink.table(sink)
  if arg[4] then req.protocol = arg[4] end
  local ok, code, headers, status = https.request(req)
  if not ok then print("error: " .. tostring(code)); os.exit(1) end
  print(code, status)
  print((table.concat(sink):gsub("\n.*", "")))
  os.exit(0)
elseif arg[1] == "info" then
  -- info HOST PORT [CAFILE]: a LuaSec-style raw client
  local ssl = require "ssl"
  local s = assert(socket.tcp())
  s:settimeout(10)
  assert(s:connect(arg[2], tonumber(arg[3])))
  local c = assert(ssl.wrap(s, { mode = "client", protocol = "any", cafile = arg[4],
                                 verify = arg[4] and "peer" or "none" }))
  c:sni(arg[2])
  local ok, err = c:dohandshake()
  if not ok then print("error: " .. tostring(err)); os.exit(1) end
  local i = c:info()
  print(i.protocol, i.cipher)
  local cert = c:getpeercertificate()
  for _, e in ipairs(cert:subject()) do print("subject", e.name, e.value) end
  for _, e in ipairs(cert:issuer()) do print("issuer", e.name, e.value) end
  print("notafter", cert:notafter())
  print("verified", tostring((c:getpeerverification())))
  print("fingerprint", i.fingerprint)
  c:send("GET / HTTP/1.0\r\nHost: " .. arg[2] .. "\r\n\r\n")
  print((c:receive("*l")))
  c:close()
  os.exit(0)
end

local passed, failed = 0, 0
local function check(ok, what)
  if ok then passed = passed + 1
  else failed = failed + 1; print("FAIL: " .. what) end
end

-- Loading ------------------------------------------------------------------
local ssl = require "ssl"
local https = require "ssl.https"
require "ssl.core"
check(ssl._VERSION == "1.3.2", "version " .. tostring(ssl._VERSION))
check(https.PORT == 443 and https.TIMEOUT == 60, "https constants")

-- newcontext -----------------------------------------------------------------
local function ctx(t) return ssl.newcontext(t) end
local _, e = ctx { mode = "server", protocol = "any" }
check(e == "server mode not supported", "server mode: " .. tostring(e))
_, e = ctx { protocol = "any" }
check(e == "invalid mode", "no mode: " .. tostring(e))
_, e = ctx { mode = "client", protocol = "tlsv1" }
check(e == "protocol tlsv1 not supported", "tlsv1: " .. tostring(e))
for _, p in ipairs { "any", "sslv23", "tlsv1_2", "tlsv1_3" } do
  check(ctx { mode = "client", protocol = p }, "protocol " .. p)
end
check(ctx { mode = "client" }, "no protocol")
_, e = ctx { mode = "client", protocol = "any", verify = "bogus" }
check(e == "invalid verify option bogus", "verify bogus: " .. tostring(e))
check(ctx { mode = "client", protocol = "any", verify = { "none" } }, "verify list")
_, e = ctx { mode = "client", protocol = "any", key = "k.pem" }
check(e == "client certificates not supported", "key: " .. tostring(e))
check(ctx { mode = "client", protocol = "any", unknown = 1, options = { "all" } }, "unknown keys ignored")

-- wrap ----------------------------------------------------------------------
local P = { mode = "client", protocol = "any" }
local w, werr = ssl.wrap(5, P)
check(w == nil and werr == "not a connected TCP socket", "wrap a number: " .. tostring(werr))
w, werr = ssl.wrap(socket.tcp(), P)
check(w == nil and werr == "not a connected TCP socket", "wrap a master socket: " .. tostring(werr))

local silent = assert(socket.bind("127.0.0.1", 0))
local _, sp = silent:getsockname(); sp = tonumber(sp)
local cl = assert(socket.connect("127.0.0.1", sp))
local peer = assert(silent:accept())
local conn = assert(ssl.wrap(cl, P))
check(tostring(conn):match("^SSL connection"), "tostring " .. tostring(conn))

-- before the handshake ---------------------------------------------------------
local r, re = conn:send("x")
check(r == nil and re == "handshake not done", "send before: " .. tostring(re))
r, re = conn:receive(1)
check(r == nil and re == "handshake not done", "receive before: " .. tostring(re))
check(conn:info() == nil and conn:getpeercertificate() == nil and conn:getpeerverification() == nil,
      "info before the handshake")

-- no hostname with verification: the fd stays plain TCP ----------------------------
local ok, herr = conn:dohandshake()
check(ok == nil and herr:match("^hostname needed"), "no sni: " .. tostring(herr))
cl:send("plain\n")
peer:settimeout(2)
check(peer:receive("*l") == "plain", "socket still plain after the refused handshake")

-- silent server: timeout, then the timeouts are cleared -----------------------------
conn:sni("localhost")
conn:settimeout(1)
local t0 = socket.gettime()
ok, herr = conn:dohandshake()
local dt = socket.gettime() - t0
check(ok == nil and herr == "timeout" and dt > 0.8 and dt < 2.5, "silent server: "
      .. tostring(herr) .. " after " .. dt)
cl:settimeout(3)
t0 = socket.gettime()
local data, rerr = cl:receive(1)
dt = socket.gettime() - t0
check(data == nil and rerr == "timeout" and dt > 2.5, "plain receive after the handshake timed out: "
      .. tostring(rerr) .. " after " .. dt)
conn:close(); peer:close(); silent:close()

-- plain-text server: the handshake fails with a message -------------------------------
local posix = require "posix"
local pport = 5092
local pid = assert(posix.spawn({ "/sys/sh/lua", "/sd/tests/luasec.lua", "server", tostring(pport) }))
socket.sleep(1)
local s2 = assert(socket.connect("127.0.0.1", pport))
local c2 = assert(ssl.wrap(s2, { mode = "client", protocol = "any", verify = "none" }))
c2:settimeout(5)
ok, herr = c2:dohandshake()
check(ok == nil and type(herr) == "string" and #herr > 0, "plain-text server: " .. tostring(herr))
c2:close()

-- https.request ----------------------------------------------------------------------
local pr, perr = https.request { url = "https://127.0.0.1/", proxy = "http://x" }
check(pr == nil and perr == "proxy not supported", "proxy: " .. tostring(perr))
pr, perr = https.request { url = "https://127.0.0.1/", create = function() end }
check(pr == nil and perr == "create function not permitted", "create: " .. tostring(perr))

-- socket.http routes https to ssl.https
local http = require "socket.http"
local hb, herr2 = http.request("https://127.0.0.1:" .. pport .. "/")
check(hb == nil and type(herr2) == "string" and #herr2 > 0, "socket.http https: " .. tostring(herr2))
posix.wait(pid)

print(passed .. " passed, " .. failed .. " failed")
os.exit(failed == 0 and 0 or 1)
