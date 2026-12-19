-- ssl.lua (task 8.17): a LuaSec-compatible client subset on the kernel's TLS
-- (<ace/tls.h>). A connection wraps a LuaSocket TCP object: the kernel
-- upgrades the fd in place, so the socket's own I/O methods serve TLS.
-- Differences from LuaSec are listed in .claude/modules/kernel/networking.md.
local core = require "ssl.core"

local M = {
  _VERSION = "1.3.2",    -- the LuaSec version whose API this follows
  _COPYRIGHT = "Ace of Clubs: a LuaSec-compatible client subset on the kernel's TLS",
}

local CONTEXT = {}       -- marks a table made by newcontext
local PROTOCOLS = { any = true, sslv23 = true, tlsv1_2 = true, tlsv1_3 = true }
local VERIFY = { none = "none", peer = "peer", client_once = "peer", fail_if_no_peer_cert = "peer" }

function M.newcontext(params)
  if type(params) ~= "table" then return nil, "invalid params" end
  if params.mode == "server" then return nil, "server mode not supported" end
  if params.mode ~= "client" then return nil, "invalid mode" end
  if params.protocol ~= nil and not PROTOCOLS[params.protocol] then
    return nil, "protocol " .. tostring(params.protocol) .. " not supported"
  end
  if params.key or params.certificate or params.certificates then
    return nil, "client certificates not supported"
  end
  local noverify = false
  local verify = params.verify
  if verify ~= nil then
    if type(verify) == "string" then verify = { verify } end
    if type(verify) ~= "table" then return nil, "invalid verify option" end
    local peer = false
    for _, v in ipairs(verify) do
      if not VERIFY[v] then return nil, "invalid verify option " .. tostring(v) end
      if VERIFY[v] == "peer" then peer = true end
    end
    noverify = not peer and #verify > 0
  end
  if params.cafile ~= nil and type(params.cafile) ~= "string" then
    return nil, "cafile must be a string"
  end
  return { [CONTEXT] = true, mode = "client", noverify = noverify, cafile = params.cafile }
end

-- "CN=a, O=b" -> { {name="CN", value="a"}, {name="O", value="b"} }
local function parse_dn(text)
  local list = {}
  for part in (text or ""):gmatch("[^,]+") do
    local name, value = part:match("^%s*([%w%.]+)=(.*)$")
    if name then list[#list + 1] = { name = name, value = value }
    elseif #list > 0 then list[#list].value = list[#list].value .. "," .. part end   -- a comma inside a value
  end
  return list
end

local Conn = {}
Conn.__index = Conn

function M.wrap(sock, p)
  if type(sock) ~= "table" and type(sock) ~= "userdata" then return nil, "not a connected TCP socket" end
  if not tostring(sock):match("^tcp{client}") then return nil, "not a connected TCP socket" end
  local ctx = p
  if type(p) ~= "table" or not p[CONTEXT] then
    local err
    ctx, err = M.newcontext(p)
    if not ctx then return nil, err end
  end
  local conn = setmetatable({ sock = sock, ctx = ctx, host = type(p) == "table" and p.host or nil }, Conn)
  conn.name = string.format("SSL connection: 0x%08x", tonumber(tostring({}):match("0x(%x+)"), 16) or 0)
  return conn
end

Conn.__tostring = function(c) return c.name end

function Conn:sni(name) self.host = name end

function Conn:dohandshake()
  if self.done then return true end
  local host = self.host
  if not host and not self.ctx.noverify then
    return nil, "hostname needed to verify the certificate (call sni)"
  end
  local ok, err = core.start(self.sock:getfd(), host, self.ctx.cafile, self.ctx.noverify, self.timeout)
  if not ok then return nil, err end
  self.done = true
  return true
end

function Conn:settimeout(...)
  self.timeout = (...)
  return self.sock:settimeout(...)
end

for _, name in ipairs { "send", "receive" } do
  Conn[name] = function(self, ...)
    if not self.done then return nil, "handshake not done" end
    return self.sock[name](self.sock, ...)
  end
end
for _, name in ipairs { "getfd", "dirty", "getstats" } do
  Conn[name] = function(self, ...) return self.sock[name](self.sock, ...) end
end

function Conn:close()
  self.sock:close()
  return 1
end

function Conn:info(field)
  if not self.done then return nil end
  local i = core.info(self.sock:getfd())
  if not i then return nil end
  local t = { protocol = i.protocol, cipher = i.cipher, fingerprint = i.fingerprint }
  if field then return t[field] end
  return t
end

function Conn:getpeercertificate(n)
  if not self.done or (n ~= nil and n ~= 1) then return nil end
  local i = core.info(self.sock:getfd())
  if not i then return nil end
  return {
    subject = function() return parse_dn(i.subject) end,
    issuer = function() return parse_dn(i.issuer) end,
    notafter = function() return os.date("!%b %e %H:%M:%S %Y GMT", i.notafter) end,
  }
end

function Conn:getpeerverification()
  if not self.done then return nil end
  local i = core.info(self.sock:getfd())
  if not i then return nil end
  if i.verified then return true end
  return false, { "certificate not verified (verify none)" }
end

return M
