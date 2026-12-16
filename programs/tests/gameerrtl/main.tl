-- Board test of the runner (test/board/game.t): a type error. The game must
-- not start (no window): the runner stops with the error and status 1.
local game = require("game")

local lives: integer = "three"

function game.update(_dt: number)
   lives = lives - 1
end
