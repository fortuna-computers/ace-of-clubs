-- tl_build.lua [--all] [--out DIR] (tasks 5.4k, 14.25c): compile a Teal project's changed .tl
-- files to DIR (default .compiled/; the IDE's Play passes a folder on the RAM drive when
-- there is one; DIR may be absolute and its parents are created) (for the IDE's Play and Build to Lua, programs/wm/ide/ide_run.c). Installed as
-- /sys/lualib/tl_build.lua and run as
--   /sys/sh/lua /sys/lualib/tl_build.lua [--all] [--out DIR]
-- with the project root as the current directory.
--
-- Every "*.tl" under the root is a source, except "*.d.tl" and what is in a folder or
-- has a name starting with "." (as the IDE's tree). X.tl is stale when .compiled/X.lua is
-- missing or older than it (strictly: FAT keeps 2-second times, so "equal" is fresh);
-- --all makes every file stale. Only stale files are compiled, so a run with nothing
-- stale never loads the compiler. Each success prints "Wrote: .compiled/X.lua"; each
-- error prints "X.tl:L:C: message" on stderr and writes nothing for that file. The other
-- stale files are still built. Exit 1 if any file had an error, else 0. With no .tl file
-- it prints "No Teal files." (exit 0). A new .compiled/ gets a .gitignore holding "*".
-- Runs on the Ace (posix.so) and, for the host test (test/teal/build.sh), on the PC.

local OUT = ".compiled"
local all = false
do
   local i = 1
   while arg and arg[i] do
      if arg[i] == "--all" then
         all = true
      elseif arg[i] == "--out" and arg[i + 1] and arg[i + 1] ~= "" then
         i = i + 1
         OUT = arg[i]:gsub("(.)/+$", "%1")
      else
         io.stderr:write("usage: tl_build.lua [--all] [--out DIR]\n")
         os.exit(2)
      end
      i = i + 1
   end
end

-- The file system: dir(path) -> names, mtime(path) -> seconds or nil, isdir(path), mkdir(path).
local fs
do
   local ok, posix = pcall(require, "posix")
   if ok then
      fs = {
         dir = function(p) return posix.dir(p) or {} end,
         mtime = function(p) local st = posix.stat(p); return st and st.mtime end,
         isdir = function(p) local st = posix.stat(p); return st ~= nil and st.type == "dir" end,
         mkdir = function(p) return posix.mkdir(p) end,
      }
   else   -- PC only (the Ace has no io.popen)
      local function sh(cmd)
         local f = io.popen(cmd .. " 2>/dev/null"); local s = f:read("a"); f:close(); return s
      end
      fs = {
         dir = function(p) local t = {}; for n in sh("ls -A '" .. p .. "'"):gmatch("[^\n]+") do t[#t + 1] = n end; return t end,
         mtime = function(p) return tonumber(sh("stat -c %Y '" .. p .. "'")) end,
         isdir = function(p) return sh("[ -d '" .. p .. "' ] && echo y") == "y\n" end,
         mkdir = function(p) return os.execute("mkdir '" .. p .. "'") end,
      }
   end
end

local function list(dir, prefix, out)
   for _, name in ipairs(fs.dir(dir == "" and "." or dir)) do
      if name:sub(1, 1) ~= "." then
         local rel = prefix .. name
         if fs.isdir(rel) then
            list(rel, rel .. "/", out)
         elseif rel:match("%.tl$") and not rel:match("%.d%.tl$") then
            out[#out + 1] = rel
         end
      end
   end
end

local function mkdirs(path)   -- the folders of "a/b/c.lua", one level at a time
   local made = path:sub(1, 1) == "/" and "/" or ""
   for part in path:gmatch("([^/]+)/") do
      made = made .. part
      if not fs.isdir(made) then
         local ok, err = fs.mkdir(made)
         if not ok then return nil, err or ("cannot create " .. made) end
      end
      made = made .. "/"
   end
   return true
end

local files = {}
list("", "", files)
table.sort(files)
if #files == 0 then
   print("No Teal files.")
   os.exit(0)
end

local stale = {}
for _, f in ipairs(files) do
   local out = fs.mtime(OUT .. "/" .. f:gsub("%.tl$", ".lua"))
   local src = fs.mtime(f)
   if all or not out or (src and src > out) then stale[#stale + 1] = f end
end
if #stale == 0 then os.exit(0) end

if not table.move then   -- tl.lua wants it; Lua 5.1 lacks it
   function table.move(a, f, e, t, b)
      b = b or a
      if t > f then
         for i = e, f, -1 do b[t + i - f] = a[i] end
      else
         for i = f, e do b[t + i - f] = a[i] end
      end
      return b
   end
end
local tl = require("tl")

if not fs.isdir(OUT) then
   local ok, err = mkdirs(OUT .. "/x")
   if not ok then
      io.stderr:write("tl_build: cannot create ", OUT, ": ", tostring(err), "\n")
      os.exit(1)
   end
   local g = io.open(OUT .. "/.gitignore", "w")
   if g then g:write("*\n"); g:close() end
end

-- One environment for the whole run, as tl_run.lua (and /sys/sh/tl, tl.sed).
local env, err = tl.new_env({
   defaults = { feat_lax = "off" },
   predefined_modules = io.open("/sys/lualib/lua55.d.tl") and { "lua55" } or {},
})
if not env then
   io.stderr:write("tl_build: ", tostring(err), "\n")
   os.exit(1)
end

local function report(errors)
   for _, e in ipairs(errors or {}) do
      io.stderr:write(e.filename, ":", e.y, ":", e.x, ": ", e.msg or "", "\n")
   end
   return errors ~= nil and #errors > 0
end

local failed = false
for _, f in ipairs(stale) do
   local result, perr = tl.process(f, env)
   if not result then
      io.stderr:write(f, ": ", tostring(perr), "\n")
      failed = true
   elseif report(result.syntax_errors) or report(result.type_errors) then
      failed = true
   else
      local lua = OUT .. "/" .. f:gsub("%.tl$", ".lua")
      local ok, merr = mkdirs(lua)
      local fd = ok and io.open(lua, "wb")
      if not fd then
         io.stderr:write("tl_build: cannot write ", lua, ": ", tostring(merr or "open failed"), "\n")
         failed = true
      else
         fd:write(tl.generate(result.ast), "\n")
         fd:close()
         print("Wrote: " .. lua)
      end
   end
end
os.exit(failed and 1 or 0)
