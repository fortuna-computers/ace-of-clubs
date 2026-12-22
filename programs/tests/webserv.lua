-- webserv.lua PORT IMAGE [direct]: with "direct" one request, answered with IMAGE; else a one-connection HTTP/1.1 server for the board test of `web` (17.5d).
-- Answers two requests on the SAME connection (keep-alive): the first with a page holding one
-- picture, the second with the file IMAGE. Prints each request line, flushed.
local socket = require("socket")
local port, image = tonumber(arg[1]), arg[2]
local srv = assert(socket.bind("127.0.0.1", port))
srv:settimeout(30)
local c = assert(srv:accept())
c:settimeout(10)
local f = assert(io.open(image, "rb"))
local pic = f:read("a")
f:close()
local direct = arg[3] == "direct"
for i = 1, direct and 1 or 2 do
    print((c:receive()))
    repeat local h = c:receive() until h == "" or h == nil
    local page = i == 1 and not direct
    local body = page and "<title>Pics</title><p>one <img src=/p.gif></p>" or pic
    local ct = page and "text/html" or "image/gif"
    c:send("HTTP/1.1 200 OK\r\nContent-Type: " .. ct .. "\r\nContent-Length: " .. #body .. "\r\n\r\n" .. body)
    io.stdout:flush()
end
c:close()
