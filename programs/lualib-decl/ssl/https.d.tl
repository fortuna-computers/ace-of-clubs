-- Teal declarations for ssl.https (https for socket.http; doc/developer/lua/lua-ssl.md).
local http = require("socket.http")

local record https
   -- request(url [, body]) returns body, code, headers, status; request(table)
   -- returns 1, code, headers, status. A table may not have `create` or `proxy`.
   request: function(url: string, body?: string): string, integer, {string:string}, string
   request: function(reqt: http.Request): integer, integer, {string:string}, string
   -- The create function socket.http calls with the request table.
   tcp: function(t?: http.Request): function(): any -- the transport object socket.http drives

   PORT: integer
   TIMEOUT: number
end

return https
