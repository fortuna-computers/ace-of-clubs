-- /sys/lualib/tl_run.lua (task 5.4j): type-check and run a Teal script the way
-- `tl run` does (programs/teal/tl, commands["run"]), for the `game` runner:
--   require "tl_run"(path)
-- Mirrors upstream's type_check_and_load: errors and warnings go to stderr as
-- path:line:col: message; any syntax or type error ends the process with
-- status 1 before the script runs. On success it installs tl's searcher, so
-- the script can require other .tl files, then runs the script.
local tl = require("tl")

local function report(category, errors)
   if not errors or #errors == 0 then return false end
   local n = #errors
   local plural = n ~= 1 and "s" or ""
   io.stderr:write(n, " ", category, plural, ":\n")
   for _, err in ipairs(errors) do
      io.stderr:write(err.filename, ":", err.y, ":", err.x, ": ", err.msg or "", "\n")
   end
   return true
end

return function(path)
   local env, err = tl.new_env({
      defaults = { feat_lax = "off" },
      -- Same global environment as /sys/sh/tl (tl.sed).
      predefined_modules = io.open("/sys/lualib/lua55.d.tl") and { "lua55" } or {},
   })
   if not env then
      io.stderr:write("tl_run: ", tostring(err), "\n")
      os.exit(1)
   end
   local result
   result, err = tl.process(path, env)
   if err then
      io.stderr:write(err, "\n")
      os.exit(1)
   end
   local bad = false
   for _, name in ipairs(env.loaded_order) do
      local r = env.loaded[name]
      if report("syntax error", r.syntax_errors) then
         bad = true
      else
         report("warning", r.warnings)
         if report("error", r.type_errors) then bad = true end
      end
   end
   if bad then os.exit(1) end
   local chunk
   chunk, err = load(tl.generate(result.ast), "@" .. path)
   if not chunk then
      io.stderr:write("tl_run: generated Lua is invalid: ", tostring(err), "\n")
      os.exit(1)
   end
   tl.loader()
   return chunk()
end
