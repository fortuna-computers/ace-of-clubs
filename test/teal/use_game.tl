-- Checked only (make teal-check), never run: the game library with the right types.
local game = require("game")

local x: number = 0
local img: game.Image
local quad: game.Quad
local sfx: game.Source

function game.conf(t: game.Config)
   t.title = "demo"; t.fullscreen = false; t.fps = 30; t.toggle = true
end
function game.load()
   img = game.graphics.newImage("a.fvb")
   quad = game.graphics.newQuad(0, 0, 8, 8)
   sfx = game.audio.newSfx({ wave = "sine", freq = 440, to = 880, length = 0.2, volume = 0.5, sustain = 1 })
   game.audio.newSource("a.wav", "static"):play()
   game.audio.newTune("t120 c d e"):setLooping(true)
   game.audio.setMusicVolume(0.5)
   game.audio.pause(false)
   print(game.audio.beep(), sfx:isPlaying(), sfx:getVolume(), sfx:isLooping())
   sfx:setVolume(1); sfx:stop()
end
function game.update(dt: number)
   if game.keyboard.isDown("right", "d") then x = x + 100 * dt end
   if game.keyboard.isDown("escape") then game.event.quit() end
   local mx, my = game.mouse.getPosition()
   print(mx + my, game.mouse.isDown(1), game.timer.getFPS(), game.timer.getTime(), game.timer.getDelta())
   game.window.setFullscreen(not game.window.getFullscreen())
end
function game.draw()
   local g = game.graphics
   g.clear(); g.clear(1)
   g.setColor(4); g.setBackgroundColor(0)
   local c: integer = g.getColor()
   g.rectangle("fill", x, 100, 20, 20)
   g.circle("line", 10, 10, 4)
   g.polygon("fill", 0, 0, 5, 0, 5, 5, 0, 5)
   g.line(0, 0, 1, 1, 2, 2)
   g.points(1, 1, 2, 2)
   g.print("Score " .. c, 4, 4, 0)
   g.draw(img, 1, 2)
   g.draw(img, quad, 1, 2, { flipx = true, rotate = 90 })
   g.scroll(1, 0, 3)
   local w, h = g.getDimensions()
   print(w + h, img:getWidth(), img:getHeight(), img:getDimensions())
   img:release()
end
function game.keypressed(key: string) print(key) end
function game.keyreleased(key: string) print(key) end
function game.mousepressed(mx: number, my: number, b: integer) print(mx, my, b) end
function game.mousereleased(mx: number, my: number, b: integer) print(mx, my, b) end
function game.mousemoved(mx: number, my: number) print(mx, my) end
function game.wheelmoved(dy: integer) print(dy) end
function game.focus(f: boolean) print(f) end
function game.quit(): boolean return false end

local cb: game.Callbacks = { update = function(dt: number) print(dt) end }
print(cb)
game.run()
