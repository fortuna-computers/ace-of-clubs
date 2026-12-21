-- ftpserv.lua: a small FTP server for the board tests (17.2b), on loopback only.
--   lua /sd/tests/ftpserv.lua PORT ROOT [FLAG...]
-- One client at a time, until killed (or after the first client has gone with -once). Paths
-- are confined to ROOT. It prints one line per command on stdout ("> CMD ARG", the
-- password as "****") for the test to check. Flags:
--   -ready    print "# listening" once the port is open
--   -once     exit when the first client has gone (QUIT or not)
--   -nomlsd   MLSD is not in FEAT and answers 500
--   -noepsv   EPSV answers 500 (clients fall back to PASV)
--   -dos      LIST answers in the DOS/IIS format
--   -drop     RETR closes the data connection after 1 KB and answers 426
--   -slow     RETR sends 1 KB per second
-- User "bad" is refused with 530; any other user is accepted.
local socket = require "socket"
local posix = require "posix"

local port, root = tonumber(arg[1]), arg[2]
if not port or not root then
  io.stderr:write("usage: lua ftpserv.lua PORT ROOT [-once -nomlsd -noepsv -dos -drop -slow -ready]\n")
  os.exit(2)
end
root = root:gsub("/+$", "")
local flags = {}
for i = 3, #arg do flags[arg[i]:sub(2)] = true end
io.stdout:setvbuf("line")

-- A client path against the current folder -> a clean virtual path, or nil above the root.
local function resolve(cwd, p)
  if p == nil or p == "" then p = "." end
  if p:sub(1, 1) ~= "/" then p = cwd .. "/" .. p end
  local parts = {}
  for seg in p:gmatch("[^/]+") do
    if seg == ".." then
      if #parts == 0 then return nil end
      parts[#parts] = nil
    elseif seg ~= "." then
      parts[#parts + 1] = seg
    end
  end
  return "/" .. table.concat(parts, "/")
end

local function real(v) return root .. (v == "/" and "" or v) end

local function names(dir)
  local t = {}
  for _, n in ipairs(posix.dir(dir) or {}) do
    if n ~= "." and n ~= ".." then t[#t + 1] = n end
  end
  table.sort(t)
  return t
end

local function list_line(kind, dir, name)
  local st = posix.stat(dir .. "/" .. name)
  if not st then return nil end
  local isdir = st.type == "dir"
  if kind == "mlsd" then
    return string.format("type=%s;size=%d;modify=%s; %s", isdir and "dir" or "file", st.size,
                         os.date("!%Y%m%d%H%M%S", st.mtime), name)
  elseif kind == "dos" then
    return string.format("%s  %s       %s %s", os.date("!%m-%d-%y", st.mtime), os.date("!%I:%M%p", st.mtime),
                         isdir and "<DIR>         " or string.format("%14d", st.size), name)
  elseif kind == "unix" then
    return string.format("%s 1 ftp ftp %12d %s %s", isdir and "drwxr-xr-x" or "-rw-r--r--", st.size,
                         os.date("!%b %d %H:%M", st.mtime), name)
  end
  return name
end

local function serve(c)
  c:settimeout(30)
  local cwd, user, rnfr, pasv = "/", nil, nil, nil
  local function say(s) c:send(s .. "\r\n") end
  local function data_conn()
    if not pasv then say("425 Use EPSV or PASV first"); return nil end
    pasv:settimeout(10)
    local d = pasv:accept()
    pasv:close(); pasv = nil
    if not d then say("425 Can't open data connection"); return nil end
    d:settimeout(10)
    return d
  end
  local function listener()
    if pasv then pasv:close() end
    pasv = assert(socket.bind("127.0.0.1", 0))
    return select(2, pasv:getsockname())
  end

  say("220 ftpserv ready")
  while true do
    local line = c:receive("*l")
    if not line then return false end
    local cmd, arg = line:match("^(%S+)%s*(.*)$")
    cmd = (cmd or ""):upper()
    print("> " .. (cmd == "PASS" and "PASS ****" or line))
    local v = resolve(cwd, arg)
    local path = v and real(v)
    if cmd == "USER" then
      user = arg; say("331 Password required")
    elseif cmd == "PASS" then
      if user == "bad" then say("530 Login incorrect") else say("230 Logged in") end
    elseif cmd == "SYST" then say("215 UNIX Type: L8")
    elseif cmd == "FEAT" then
      c:send("211-Features:\r\n" .. (flags.nomlsd and "" or " MLSD\r\n") .. " UTF8\r\n SIZE\r\n" ..
             (flags.noepsv and "" or " EPSV\r\n") .. "211 End\r\n")
    elseif cmd == "OPTS" or cmd == "TYPE" or cmd == "NOOP" then say("200 OK")
    elseif cmd == "PWD" then say('257 "' .. cwd .. '" is the current directory')
    elseif cmd == "CWD" or cmd == "CDUP" then
      if cmd == "CDUP" then v = resolve(cwd, ".."); path = v and real(v) end
      local st = path and posix.stat(path)
      if st and st.type == "dir" then cwd = v; say("250 OK") else say("550 No such folder") end
    elseif cmd == "EPSV" then
      if flags.noepsv then say("500 EPSV not understood")
      else say("229 Entering Extended Passive Mode (|||" .. listener() .. "|)") end
    elseif cmd == "PASV" then
      local p = listener()
      say(string.format("227 Entering Passive Mode (127,0,0,1,%d,%d)", p // 256, p % 256))
    elseif cmd == "LIST" or cmd == "NLST" or cmd == "MLSD" then
      local target = arg:sub(1, 1) == "-" and cwd or arg
      v = resolve(cwd, target); path = v and real(v)
      local st = path and posix.stat(path)
      if cmd == "MLSD" and flags.nomlsd then say("500 MLSD not understood")
      elseif not st or st.type ~= "dir" then say("550 No such folder")
      else
        local d = data_conn()
        if d then
          say("150 Here comes the listing")
          local kind = cmd == "MLSD" and "mlsd" or cmd == "NLST" and "name" or flags.dos and "dos" or "unix"
          for _, n in ipairs(names(path)) do
            local l = list_line(kind, path, n)
            if l then d:send(l .. "\r\n") end
          end
          d:close()
          say("226 Done")
        end
      end
    elseif cmd == "RETR" then
      local st = path and posix.stat(path)
      local f = st and st.type == "file" and io.open(path, "rb")
      if not f then say("550 No such file")
      else
        local d = data_conn()
        if d then
          say("150 Opening data connection")
          local dropped = false
          while true do
            local block = f:read(flags.drop and 1024 or flags.slow and 1024 or 4096)
            if not block then break end
            d:send(block)
            if flags.drop then dropped = true; break end
            if flags.slow then socket.sleep(1) end
          end
          d:close()
          say(dropped and "426 Connection closed; transfer aborted" or "226 Transfer complete")
        end
        f:close()
      end
    elseif cmd == "STOR" then
      local f = path and arg ~= "" and io.open(path, "wb")
      if not f then say("550 Can't create file")
      else
        local d = data_conn()
        if d then
          say("150 Ok to send data")
          while true do
            local block, err, partial = d:receive(4096)
            block = block or partial
            if block and #block > 0 then f:write(block) end
            if err then break end
          end
          d:close()
          say("226 Transfer complete")
        end
        f:close()
      end
    elseif cmd == "SIZE" then
      local st = path and posix.stat(path)
      if st and st.type == "file" then say("213 " .. st.size) else say("550 No such file") end
    elseif cmd == "DELE" then
      local st = path and posix.stat(path)
      if st and st.type == "file" and os.remove(path) then say("250 Deleted") else say("550 Can't delete") end
    elseif cmd == "MKD" then
      if path and posix.mkdir(path) then say('257 "' .. v .. '" created') else say("550 Can't create folder") end
    elseif cmd == "RMD" then
      if path and posix.rmdir(path) then say("250 Removed") else say("550 Can't remove folder") end
    elseif cmd == "RNFR" then
      if path and posix.stat(path) then rnfr = path; say("350 Ready for RNTO") else say("550 No such file") end
    elseif cmd == "RNTO" then
      if rnfr and path and os.rename(rnfr, path) then say("250 Renamed") else say("550 Can't rename") end
      rnfr = nil
    elseif cmd == "QUIT" then
      say("221 Bye")
      return true
    else
      say("502 Command not implemented")
    end
  end
end

local server = assert(socket.bind("127.0.0.1", port))
if flags.ready then print("# listening") end -- a test waits for this line (bt.lua wait-file)
while true do
  local c = server:accept()
  serve(c)
  c:close()
  if flags.once then break end
end
server:close()
