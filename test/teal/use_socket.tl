-- Checked only (make teal-check), never run: socket, ltn12, mime, socket.url,
-- socket.http, ssl and ssl.https with the right types.
local socket = require("socket")
local http = require("socket.http")
local url = require("socket.url")
local ltn12 = require("ltn12")
local mime = require("mime")
local ssl = require("ssl")
local https = require("ssl.https")

local tcp = assert(socket.tcp())
tcp:settimeout(5)
assert(tcp:connect("example.com", 80))
tcp:send("HEAD / HTTP/1.0\r\n\r\n")
local line, err, partial = tcp:receive("*l")
print(line, err, partial, tcp:receive(10), tcp:getfd(), tcp:dirty(), tcp:getpeername())
tcp:setoption("tcp-nodelay", true)
tcp:close()

local server = assert(socket.bind("*", 8080, 4))
local ip, port = server:getsockname()
local client = server:accept()
print(ip, port, client)
server:close()

local udp = assert(socket.udp())
udp:setpeername("127.0.0.1", 9)
udp:send("x")
local data, from, fport = udp:receivefrom(100)
print(data, from, fport)
udp:close()

local readable, writable = socket.select({ tcp }, { tcp }, 0.5)
print(#readable + #writable, socket.gettime(), socket.dns.toip("127.0.0.1"), socket.dns.gethostname())
socket.sleep(0.1)
local try = socket.newtry(function() end)
local safe = socket.protect(function(): string return try("x") as string end)
print(safe(), socket.BLOCKSIZE)
for _, a in ipairs((socket.dns.getaddrinfo("localhost"))) do print(a.family, a.addr) end

local parsed = url.parse("http://user@host:80/p?q=1#f")
print(parsed.host, parsed.port, url.build(parsed), url.escape("a b"), url.absolute("http://h/a/", "b"))

local chunks: {string} = {}
local ok, code, headers, status = http.request{
   url = "http://example.com/", method = "POST", headers = { ["content-length"] = "3" },
   source = ltn12.source.string("abc"), sink = ltn12.sink.table(chunks), redirect = true }
print(ok, code, headers["content-type"], status, table.concat(chunks))
local body, c2 = http.request("http://example.com/")
print(body, c2 + 1)
local b2, c3 = https.request("https://example.com/")
print(b2, c3)
ltn12.pump.all(ltn12.source.file(io.stdin), ltn12.sink.file(io.stdout))
print(ltn12.pump.step(ltn12.source.empty(), ltn12.sink.null()))
local f = ltn12.filter.chain(mime.encode("base64"), mime.wrap("base64"))
print(f("x"), (mime.b64("abc")), (mime.unb64("YWJj")))

local conn = assert(socket.tcp())
assert(conn:connect("example.com", 443))
local sconn = assert(ssl.wrap(conn, { mode = "client", protocol = "any", verify = "none" }))
sconn:sni("example.com")
assert(sconn:dohandshake())
local cert = sconn:getpeercertificate()
print(sconn:info().cipher, sconn:info("protocol"), cert:notafter(), cert:subject()[1].name, sconn:getpeerverification())
sconn:send("x")
print(sconn:receive("*l"))
sconn:close()
local ctx = assert(ssl.newcontext({ mode = "client", cafile = "/sd/ca.pem" }))
print(ssl.wrap(socket.tcp(), ctx))
