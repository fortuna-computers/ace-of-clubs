local greet = require("greet")
local function shout(s)
   return greet.hello(s):upper()
end
print(shout("x"))
