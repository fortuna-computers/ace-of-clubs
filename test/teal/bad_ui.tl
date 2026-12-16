local ui = require("ui")
local win = ui.window{ title = "x", w = 10, h = 10 }
local b = win:button{ x = 1, y = 1, w = 5, h = 5, text = "b" }
local n: integer = b.text
