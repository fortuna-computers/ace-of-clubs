-- Teal declarations for ssl (a client-only LuaSec subset, doc/developer/lua/lua-ssl.md).
local socket = require("socket")

local record ssl
   -- Parameters of newcontext and wrap. Only client mode is supported.
   record Params
      mode: string -- "client"
      protocol: string -- "any", "sslv23", "tlsv1_2" or "tlsv1_3"
      verify: string | {string} -- "none", "peer", ...; default: verify
      cafile: string
      options: any -- accepted and ignored
      host: string -- the name for SNI and certificate checking (wrap only)
   end

   -- What newcontext returns; opaque.
   record Context
   end

   record DNEntry
      name: string
      value: string
   end

   record Certificate
      subject: function(self: Certificate): {DNEntry}
      issuer: function(self: Certificate): {DNEntry}
      notafter: function(self: Certificate): string -- "Mon DD HH:MM:SS YYYY GMT"
   end

   record Info
      protocol: string
      cipher: string
   end

   record Connection
      sni: function(self: Connection, name: string)
      dohandshake: function(self: Connection): boolean, string
      send: function(self: Connection, data: string, i?: integer, j?: integer): integer, string, integer
      receive: function(self: Connection, pattern?: string | integer, prefix?: string): string, string, string
      settimeout: function(self: Connection, value: number, mode?: string): integer
      close: function(self: Connection): integer
      getfd: function(self: Connection): integer
      dirty: function(self: Connection): boolean
      getstats: function(self: Connection): integer, integer, number
      info: function(self: Connection): Info
      info: function(self: Connection, field: string): string
      getpeercertificate: function(self: Connection, n?: integer): Certificate
      getpeerverification: function(self: Connection): boolean, {string}
   end

   newcontext: function(params: Params): Context, string
   wrap: function(sock: socket.TCP, params: Params): Connection, string
   wrap: function(sock: socket.TCP, ctx: Context): Connection, string

   _VERSION: string
   _COPYRIGHT: string
end

return ssl
