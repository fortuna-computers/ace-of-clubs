local socket = require("socket")
local tcp = socket.tcp()
tcp:connect("example.com", "80")
