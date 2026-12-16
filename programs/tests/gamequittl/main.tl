-- Board test of the runner (test/board/game.t): a Teal game that draws one
-- frame, then quits.
local game = require("game")

local steps = 0

function game.update(_dt: number)
   steps = steps + 1
   if steps > 2 then game.event.quit() end
end

function game.draw()
   game.graphics.clear()
end
