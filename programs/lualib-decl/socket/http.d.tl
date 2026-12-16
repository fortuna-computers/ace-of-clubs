-- Teal declarations for socket.http (LuaSocket's HTTP client).
local ltn12 = require("ltn12")

local record http
   -- The table form of request (also used by ssl.https).
   record Request
      url: string
      method: string -- default "GET"
      headers: {string:string}
      source: ltn12.Source
      sink: ltn12.Sink
      step: function(src: ltn12.Source, snk: ltn12.Sink): integer, string
      proxy: string
      redirect: boolean
      create: function(): any -- makes the transport object; any because ssl.https supplies its own
      scheme: string
      host: string
      port: integer
      path: string
      user: string
      password: string
      -- ssl.https only
      verify: string
      cafile: string
   end

   -- request(url [, body]) returns body, code, headers, status.
   -- request(table) returns 1, code, headers, status (the body goes to the sink).
   request: function(url: string, body?: string): string, integer, {string:string}, string
   request: function(reqt: Request): integer, integer, {string:string}, string

   TIMEOUT: number
   PORT: integer
   USERAGENT: string
   PROXY: string
end

return http
