-- ssl.https (task 8.17): LuaSec's https client API, our own code. Verifies
-- certificates by default; redirects are left to socket.http.
local socket = require "socket"
local ssl = require "ssl"
local http = require "socket.http"

local try = socket.try

local M = { PORT = 443, TIMEOUT = 60 }

local function default_create(t)
  local params = {
    mode = "client", protocol = "any",
    verify = t.verify, cafile = t.cafile, options = t.options,
  }
  for k, v in pairs(t) do if params[k] == nil then params[k] = v end end
  params.mode = "client"
  return params
end

-- The create function socket.http calls with the request table.
function M.tcp(t)
  local params = default_create(t or {})
  return function()
    local conn = { sock = socket.tcp() }
    conn.sock:settimeout(M.TIMEOUT)
    local function wrapped(name)
      return function(_, ...) return conn.ssl[name](conn.ssl, ...) end
    end
    function conn:settimeout() return self.sock:settimeout(M.TIMEOUT) end
    function conn:connect(host, port)
      try(self.sock:connect(host, port))
      self.ssl = try(ssl.wrap(self.sock, params))
      self.ssl:sni((tostring(host):gsub("^%[(.*)%]$", "%1")))
      self.ssl:settimeout(M.TIMEOUT)
      try(self.ssl:dohandshake())
      for _, name in ipairs { "send", "receive", "getfd", "dirty", "getstats", "close",
                              "info", "getpeercertificate", "getpeerverification" } do
        self[name] = wrapped(name)
      end
      return 1
    end
    function conn:close() return self.sock:close() end
    return conn
  end
end

-- Same results as socket.http.request; the URL's scheme picks the transport
-- (https goes through socket.http's SCHEMES.https, which loads this module).
function M.request(reqt, body)
  if type(reqt) == "table" then
    if reqt.create then return nil, "create function not permitted" end
    if reqt.proxy then return nil, "proxy not supported" end
  end
  if http.PROXY then return nil, "proxy not supported" end
  return http.request(reqt, body)
end

return M
