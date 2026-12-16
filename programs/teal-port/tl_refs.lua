-- tl_refs.lua FILE: where each name in FILE is defined (task 5.4g1, for the IDE's
-- "Go to definition", programs/wm/ide/ide_def.c). Installed as /sys/lualib/tl_refs.lua and run as
--   /sys/sh/lua /sys/lualib/tl_refs.lua FILE
-- with the project root as the current directory, so `require`s of project modules
-- resolve through package.path ("./?.lua", "./?.tl"; "?.d.tl" beside a module wins).
--
-- Output, one line per name whose definition is known, sorted by line then column:
--   L:C:LEN PATH:DL:DC
-- 1-based lines and columns, in bytes; LEN is the name's length in bytes; PATH is
-- the definition's file as tl reports it (relative to the cwd when under it, else
-- absolute). A definition in a .d.tl file counts. Exit 0 even with type errors
-- (lax mode for .lua, keep_going for the rest); exit 1, with the reason on
-- stderr, when FILE can't be read or tl fails.
--
-- How (tl 0.24.8, programs/teal/tl.lua; the CLI's `tl types` does the same run):
--   env = tl.new_env{ predefined_modules = {"lua55"} }; env.keep_going = true;
--   env.report_types = true; tl.process(FILE, env); tr = env.reporter:get_report().
--   tr.by_pos[file][y][x]   -> type number at a node's position (a name; for a.b and a:b
--                              the node sits on the "." or ":")
--   tr.types[n]             -> { str, file, y, x, ref, ... }: file/y/x is where that type
--                              was declared (simple types like integer have none); ref is the
--                              record a nominal type names
--   tr.symbols_by_file[file]-> { {y, x, name, typeid}, ... } with "@{" / "@}" scope marks
--                              (the list tl.symbols_in_scope walks): the declarations of
--                              locals, in scope order, at the declaring name's position.
-- tl.lex(input) gives the name tokens (the report has no token list).
-- Rules: a plain name is the nearest declaration of it in scope (symbols), else its type's
-- declaration; a field or method (a.b, a:b) is its type's declaration, or, for a field of a
-- simple type, its line in the receiver's record body. Declarations that are not files (tl's
-- built-in stdlib) are dropped. A definition's column is moved onto the name when the name is
-- on that line.
-- Runs on Lua 5.1 (the PC, host tests) and 5.5 (the Ace).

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

local function die(msg)
   io.stderr:write("tl_refs: ", msg, "\n")
   os.exit(1)
end

local file = arg and arg[1]
if not file then die("usage: tl_refs.lua FILE") end

local fh = io.open(file, "rb")
if not fh then die("cannot read " .. file) end
local source = fh:read("*a")
fh:close()

local ok, tl = pcall(require, "tl")
if not ok then die("cannot load tl: " .. tostring(tl)) end

local lax = file:match("%.lua$") ~= nil
local predefined
if tl.search_module("lua55", true) then predefined = { "lua55" } end
local env, err = tl.new_env({
   defaults = { feat_lax = lax and "on" or "off", gen_compat = "off" },
   predefined_modules = predefined,
})
if not env then die(tostring(err)) end
env.keep_going = true
env.report_types = true

local lexed, tokens = pcall(tl.lex, source, file)
if not lexed then die("lex failed: " .. tostring(tokens)) end
local pok, perr = pcall(tl.process_string, source, lax, env, file)
if not pok then die("tl failed: " .. tostring(perr)) end

local reporter = env.reporter
local tr = reporter and reporter:get_report()
if not tr or not tr.by_pos[file] then return end   -- nothing typed (empty file, fatal syntax error)

local by_pos = tr.by_pos[file]
local symbols = tr.symbols_by_file[file] or {}

-- Source lines of the files definitions point into (nil for files that are not readable).
local line_cache = {}
local function lines_of(path)
   if line_cache[path] == nil then
      local f = io.open(path, "rb")
      local t = false
      if f then
         t = {}
         for l in f:lines() do t[#t + 1] = l end
         f:close()
      end
      line_cache[path] = t
   end
   return line_cache[path] or nil
end

-- A type's declaring file counts when it is a real file (not tl's built-in stdlib).
local function real(path)
   if not path or path:match("^@") or path == "stdlib.d.tl" or path == "prelude.d.tl" then
      return false
   end
   return lines_of(path) ~= nil
end

local function clean(path) return (path:gsub("^%./", "")) end

local function is_ident_char(c) return c ~= "" and c:match("[%w_]") ~= nil end

-- Column of the word `name` on line y of `path`, searching from column x, then from the start.
local function name_col(path, y, x, name)
   local lines = lines_of(path)
   local line = lines and lines[y]
   if not line then return x end
   for _, from in ipairs({ x, 1 }) do
      local s = from
      while true do
         local a, b = line:find(name, s, true)
         if not a then break end
         if not is_ident_char(line:sub(a - 1, a - 1)) and not is_ident_char(line:sub(b + 1, b + 1)) then
            return a
         end
         s = a + 1
      end
   end
   return x
end

-- The declaration of `name` in scope at (y, x): the walk of tl.symbols_in_scope, which
-- returns the declaring position instead of the type.
local function scope_decl(name, y, x)
   local lo, hi, n = 1, #symbols, 0   -- n: last symbol at or before (y, x)
   while lo <= hi do
      local mid = math.floor((lo + hi) / 2)
      local s = symbols[mid]
      if s[1] < y or (s[1] == y and s[2] <= x) then
         n = mid
         lo = mid + 1
      else
         hi = mid - 1
      end
   end
   while n >= 1 do
      local s = symbols[n]
      if s[3] == "@{" then
         n = n - 1
      elseif s[3] == "@}" then
         n = s[4]
      elseif s[3] == name then
         return s[1], s[2]
      else
         n = n - 1
      end
   end
end

local function type_at(y, x)
   local row = by_pos[y]
   local n = row and row[x]
   return n and tr.types[n]
end

-- A definition of the type's declaration, as (path, y, x) or nil.
local function type_decl(ti, name)
   if not ti or not ti.y or not real(ti.file) then return nil end
   return ti.file, ti.y, name_col(ti.file, ti.y, ti.x, name)
end

-- Field `name` of the record `ti` (a nominal type follows its ref): its line in the record body.
local function field_in_record(ti, name)
   for _ = 1, 5 do
      if ti and ti.ref then ti = tr.types[ti.ref] else break end
   end
   if not ti or not ti.y or not real(ti.file) then return nil end
   local lines = lines_of(ti.file)
   local indent = #(lines[ti.y]:match("^%s*"))
   for k = ti.y + 1, #lines do
      local line = lines[k]
      local lead = line:match("^(%s*)end%f[^%w_]")
      if lead and #lead <= indent then return nil end
      local a = line:match("^%s*()" .. name:gsub("%p", "%%%0") .. "%s*[:=]")
      if a then return ti.file, k, a end
   end
end

local out = {}
for i, tok in ipairs(tokens) do
   if tok.kind == "identifier" then
      local prev = tokens[i - 1]
      local name = tok.tk
      local dpath, dy, dx
      if prev and (prev.tk == "." or prev.tk == ":") then
         dpath, dy, dx = type_decl(type_at(prev.y, prev.x), name)
         if not dpath then
            -- The receiver's node sits on its own "." / ":" for a.b.c, else on the name.
            local r = tokens[i - 2]
            if r and r.kind == "identifier" then
               local rp = tokens[i - 3]
               local key = (rp and (rp.tk == "." or rp.tk == ":")) and rp or r
               dpath, dy, dx = field_in_record(type_at(key.y, key.x), name)
            end
         end
      else
         local sy, sx = scope_decl(name, tok.y, tok.x)
         if sy then
            dpath, dy, dx = file, sy, name_col(file, sy, sx, name)
         else
            dpath, dy, dx = type_decl(type_at(tok.y, tok.x), name)
         end
      end
      if dpath then
         dpath = clean(dpath)
         if not (dpath == clean(file) and dy == tok.y and dx == tok.x) then
            out[#out + 1] = string.format("%d:%d:%d %s:%d:%d", tok.y, tok.x, #name, dpath, dy, dx)
         end
      end
   end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
