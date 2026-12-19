-- Catch in Teal: move the paddle with the arrow keys and catch the falling
-- stars. Run it with: game /sys/demos/catchtl   (no game.run(): the runner calls it)
local game = require("game")

local record Star
   x: number
   y: number
end

local W, H = 320, 240
local paddle: number
local stars: {Star}
local score: integer
local lives: integer
local since: number

local function reset()
   paddle, stars, score, lives, since = 140, {}, 0, 3, 0
end

function game.load()
   game.graphics.setBackgroundColor(1)
   reset()
end

function game.update(dt: number)
   if game.keyboard.isDown("escape") then game.event.quit() return end
   if lives == 0 then return end
   if game.keyboard.isDown("left") then paddle = math.max(0, paddle - 200 * dt) end
   if game.keyboard.isDown("right") then paddle = math.min(W - 40, paddle + 200 * dt) end
   since = since + dt
   if since > 0.8 then
      since = 0
      stars[#stars + 1] = { x = math.random(8, W - 8), y = 0 }
   end
   for i = #stars, 1, -1 do
      local s = stars[i]
      s.y = s.y + 90 * dt
      if s.y >= H - 16 then
         if s.x >= paddle and s.x <= paddle + 40 then score = score + 1
         else lives = lives - 1 end
         table.remove(stars, i)
      end
   end
end

function game.keypressed(key: string)
   if key == "return" and lives == 0 then reset() end
end

function game.draw()
   local g = game.graphics
   g.clear()
   g.setColor(14)
   for _, s in ipairs(stars) do g.circle("fill", s.x, s.y, 4) end
   g.setColor(10)
   g.rectangle("fill", paddle, H - 12, 40, 8)
   g.setColor(15)
   g.print("Score " .. score .. "  Lives " .. lives, 4, 4, 0)
   if lives == 0 then g.print("Game over - Enter restarts", 80, 110, 0) end
end
