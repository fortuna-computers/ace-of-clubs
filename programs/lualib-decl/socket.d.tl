-- Teal declarations for socket (LuaSocket 3.1.0, doc/developer/lua/lua-socket.md).
-- A call that fails returns nil, an error message; the declarations list the
-- success type first and `string` after it.

local record socket
   -- Both TCP object kinds (master, client and server) share one record.
   record TCP
      accept: function(self: TCP): TCP, string
      bind: function(self: TCP, address: string, port: integer): integer, string
      close: function(self: TCP): integer
      connect: function(self: TCP, address: string, port: integer): integer, string
      dirty: function(self: TCP): boolean
      getfamily: function(self: TCP): string
      getfd: function(self: TCP): integer
      getoption: function(self: TCP, name: string): any, string -- the type depends on the option
      getpeername: function(self: TCP): string, integer, string
      getsockname: function(self: TCP): string, integer, string
      getstats: function(self: TCP): integer, integer, number
      setstats: function(self: TCP, received: integer, sent: integer, age: number): integer
      listen: function(self: TCP, backlog: integer): integer, string
      -- pattern: "*l" (line), "*a" (all), or a byte count; prefix is put before the data.
      -- Returns the data, or nil, the error and what was read so far.
      receive: function(self: TCP, pattern?: string | integer, prefix?: string): string, string, string
      send: function(self: TCP, data: string, i?: integer, j?: integer): integer, string, integer
      setfd: function(self: TCP, fd: integer)
      setoption: function(self: TCP, name: string, value?: any): integer, string -- a boolean, integer or table, by option
      setpeername: function(self: TCP, address: string, port: integer): integer, string
      setsockname: function(self: TCP, address: string, port: integer): integer, string
      settimeout: function(self: TCP, value: number, mode?: string): integer -- mode: "b" (block) or "t" (total)
      shutdown: function(self: TCP, how: string): integer, string
   end

   record UDP
      close: function(self: UDP): integer
      dirty: function(self: UDP): boolean
      getfamily: function(self: UDP): string
      getfd: function(self: UDP): integer
      getoption: function(self: UDP, name: string): any, string -- the type depends on the option
      getpeername: function(self: UDP): string, integer, string
      getsockname: function(self: UDP): string, integer, string
      receive: function(self: UDP, size?: integer): string, string
      receivefrom: function(self: UDP, size?: integer): string, string, integer
      send: function(self: UDP, data: string): integer, string
      sendto: function(self: UDP, data: string, ip: string, port: integer): integer, string
      setfd: function(self: UDP, fd: integer)
      setoption: function(self: UDP, name: string, value?: any): integer, string -- a boolean, integer or table, by option
      setpeername: function(self: UDP, address: string, port?: integer): integer, string
      setsockname: function(self: UDP, address: string, port: integer): integer, string
      settimeout: function(self: UDP, value: number, mode?: string): integer
   end

   record AddrInfo
      family: string -- "inet" or "inet6"
      addr: string
   end

   record DNS
      toip: function(name: string): string, any -- the address and a table of the host's info; on failure nil and the message
      tohostname: function(address: string): string, any -- the name and a table of the host's info; on failure nil and the message
      getaddrinfo: function(host: string): {AddrInfo}, string
      getnameinfo: function(address: string): string, string
      gethostname: function(): string
   end
   dns: DNS

   tcp: function(): TCP, string
   tcp4: function(): TCP, string
   tcp6: function(): TCP, string
   udp: function(): UDP, string
   udp4: function(): UDP, string
   udp6: function(): UDP, string
   connect: function(address: string, port: integer, laddress?: string, lport?: integer, family?: string): TCP, string
   connect4: function(address: string, port: integer, laddress?: string, lport?: integer): TCP, string
   connect6: function(address: string, port: integer, laddress?: string, lport?: integer): TCP, string
   bind: function(host: string, port: integer, backlog?: integer): TCP, string

   -- The tables hold socket objects.
   select: function(recvt: {any}, sendt: {any}, timeout?: number): {any}, {any}, string -- any: TCP or UDP objects (the result tables are also keyed by object)
   gettime: function(): number
   sleep: function(time: number)
   skip: function(d: integer, ...: any): any... -- returns all but the first d values

   -- try(...) raises when its first argument is nil; protect catches that.
   newtry: function(finalizer?: function()): function(...: any): any...
   protect: function(f: function(...: any): any...): function(...: any): any...
   try: function(...: any): any...

   -- Sources and sinks for a socket (ltn12 types, kept loose here).
   source: function(mode: string, socket: any, length?: integer): function(): string, string -- socket: a TCP or UDP object
   sink: function(mode: string, socket: any): function(chunk: string): integer, string
   sourcet: {string:function}
   sinkt: {string:function}
   choose: function(t: {string:function}): function(name: string, ...: any): any

   BLOCKSIZE: integer
   _VERSION: string
   _SETSIZE: integer
end

return socket
