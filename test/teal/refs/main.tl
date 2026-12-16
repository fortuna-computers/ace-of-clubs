local util = require("util")
local m = require("greet")

local u: util = { n = 1, label = "x" }
local x = 5
print(u:bump(x))
print(u.label, util.twice(x))
do
   local print = 3
   print = print + 1
end
local function foo(p: number): number
   return p + x
end
print(foo(2), m.hello("a"))
