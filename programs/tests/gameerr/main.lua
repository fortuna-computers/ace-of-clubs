-- Board test of the runner (test/board/game.t): an error in update.
function game.update(dt)
  error("gameerr: boom")
end
