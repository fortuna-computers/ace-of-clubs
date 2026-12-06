-- dltest.lua: checks Lua C modules (task 5.1): require of a C module through
-- the kernel's dlopen, the module calling Lua's API, the kernel and environ.
-- Run: lua /rom/tests/dltest.lua      Prints failures and a summary.
local passed, failed = 0, 0
local function check(ok, what)
  if ok then passed = passed + 1
  else failed = failed + 1; print("FAIL: " .. what) end
end

check(package.cpath == "/sd/lib/lua/?.so;/rom/lualib/?.so;./?.so", "default cpath: " .. package.cpath)
check(package.path:find("/rom/lualib/?.lua", 1, true) ~= nil, "default path: " .. package.path)

package.cpath = "/rom/tests/?.so"
local ok, luamod = pcall(require, "luamod")
check(ok, "require luamod: " .. tostring(luamod))
if ok then
  check(luamod.add(2, 3) == 5, "add")
  check(math.type(luamod.pid()) == "integer" and luamod.pid() > 0, "pid")
  local got, walked = luamod.env("PATH")
  check(got ~= nil and got == walked, "env PATH: " .. tostring(got) .. " / " .. tostring(walked))
  check(luamod.env("NO_SUCH_VARIABLE") == nil, "env of an unset name")
  check(luamod.count() == 1 and luamod.count() == 2, "count")
  check(require("luamod") == luamod, "second require gives the same table")
end

local missing, message = pcall(require, "nothing_here")
check(not missing and message:find("/rom/tests/nothing_here.so", 1, true) ~= nil,
      "require of a missing module names the path: " .. tostring(message))

local f, err = package.loadlib("/rom/tests/hello", "luaopen_hello")
check(f == nil and err:find("undefined symbol: luaopen_hello", 1, true) ~= nil,
      "loadlib of a program: " .. tostring(err))
f, err = package.loadlib("/rom/tests/luamod.so", "*")
check(f == true, "loadlib with '*': " .. tostring(err))

print(string.format("dltest.lua: %d passed, %d failed", passed, failed))
if failed > 0 then os.exit(1) end
