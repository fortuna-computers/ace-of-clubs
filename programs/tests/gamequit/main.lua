-- Board test of the runner (test/board/game.t): draws one frame, then quits.
local steps = 0
function game.update(dt)
  steps = steps + 1
  if steps > 2 then game.event.quit() end
end
function game.draw()
  game.graphics.clear()
  game.graphics.print("gamequit", 4, 4, 0)
end
