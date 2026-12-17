# Applied to upstream's tl.lua (programs/teal/tl.lua) wherever it is installed or
# tested (task 5.4l): load the type-checked prelude and standard library from a
# snapshot built on the PC (tl_stdlib.luac, by tl_snapshot.lua) instead of
# checking them again in every run (~3.4 s on the board).
#
# 1. The parser's node_mt (a __tostring for AST nodes) is a local inside the parser's
#    do block; some stdlib types hold AST nodes (macro expressions), so the loader
#    must re-apply it: declare it at module scope and assign it there instead.
/^local type_mt = {$/i\
local node_mt\

s|^   local node_mt = {$|   node_mt = {|
# 2. After the module state the snapshot continues (last_typeid, fresh_typevar_ctr):
#    the loader, and _snapshot_state for the generator to read those locals.
#    A snapshot holds plain tables; the loader puts back the two __tostring
#    metatables on the nodes it lists (types: type_mt, nodes: node_mt).
#    Lua 5.1 (the PC's refs test) has no package.searchpath: no snapshot there.
/^local fresh_typevar_ctr = 1$/a\
\
local function load_stdlib_snapshot()\
   if not package.searchpath then return nil end\
   local tl_path = package.searchpath("tl", package.path)\
   if not tl_path then return nil end\
   local file = tl_path:gsub("[^/]*$", "") .. "tl_stdlib.luac"\
   local f = io.open(file, "rb")\
   if not f then return nil end\
   f:close()\
   local ok, snap = pcall(function() return assert(loadfile(file))() end)\
   local why\
   if not ok then\
      why = tostring(snap)\
   elseif type(snap) ~= "table" or snap.version ~= VERSION then\
      why = "made by tl " .. tostring(type(snap) == "table" and snap.version) .. ", this is tl " .. VERSION\
   end\
   if why then\
      io.stderr:write("tl: stdlib snapshot not used: ", why, "\\n")\
      return nil\
   end\
   for _, t in ipairs(snap.types) do setmetatable(t, type_mt) end\
   for _, t in ipairs(snap.nodes) do setmetatable(t, node_mt) end\
   last_typeid = snap.last_typeid\
   fresh_typevar_ctr = snap.fresh_typevar_ctr\
   return snap.globals\
end\
\
tl._snapshot_state = function()\
   return stdlib_globals, last_typeid, fresh_typevar_ctr, VERSION, type_mt, node_mt\
end
# 3. new_env: try the snapshot first; the upstream check runs only without one.
#    The global TL_NO_SNAPSHOT (set by tl_snapshot.lua) skips it, so a rebuild
#    never copies an old snapshot.
s|^   if not stdlib_globals then$|   if not stdlib_globals and not TL_NO_SNAPSHOT then stdlib_globals = load_stdlib_snapshot() end\n&|
