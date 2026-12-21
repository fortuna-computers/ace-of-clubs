-- Teal declarations for /sys/lualib/game.so (doc/game/game-lua.md).

-- The callbacks the game loop calls; all optional. A script can annotate its
-- own table: local cb: game.Callbacks = { update = function(dt: number) end }.
local interface GameCallbacks
   conf: function(t: game.Config)
   load: function()
   update: function(dt: number)
   draw: function()
   keypressed: function(key: string)
   keyreleased: function(key: string)
   mousepressed: function(x: number, y: number, button: integer)
   mousereleased: function(x: number, y: number, button: integer)
   mousemoved: function(x: number, y: number)
   wheelmoved: function(dy: integer)
   focus: function(focused: boolean)
   quit: function(): boolean -- return true to stay
end

local record game is GameCallbacks
   -- game.conf's table: the defaults, changed in place.
   record Config
      title: string
      fullscreen: boolean
      fps: integer -- 1-60
      toggle: boolean
   end

   -- The type of a script's own callback table.
   type Callbacks = GameCallbacks

   -- Palette index 0-15.
   type Color = integer

   record Image
      getWidth: function(self: Image): integer
      getHeight: function(self: Image): integer
      getDimensions: function(self: Image): integer, integer
      release: function(self: Image)
   end

   record Quad
   end

   record DrawOptions
      flipx: boolean
      flipy: boolean
      rotate: integer -- 0, 90, 180 or 270, clockwise
   end

   record Graphics
      setColor: function(c: Color)
      getColor: function(): Color
      setBackgroundColor: function(c: Color)
      clear: function(c?: Color)
      rectangle: function(mode: string, x: number, y: number, w: number, h: number) -- mode: "fill" or "line"
      circle: function(mode: string, x: number, y: number, r: number)
      polygon: function(mode: string, x1: number, y1: number, x2: number, y2: number, x3: number, y3: number, ...: number)
      line: function(x1: number, y1: number, x2: number, y2: number, ...: number)
      points: function(x1: number, y1: number, ...: number)
      print: function(text: string, x: number, y: number, font?: integer) -- font 0-4
      newImage: function(path: string): Image
      newQuad: function(x: number, y: number, w: number, h: number): Quad
      draw: function(image: Image, x: number, y: number, opts?: DrawOptions)
      draw: function(image: Image, quad: Quad, x: number, y: number, opts?: DrawOptions)
      scroll: function(dx: number, dy: number, color?: Color)
      getDimensions: function(): integer, integer
   end

   record Keyboard
      isDown: function(name: string, ...: string): boolean
   end

   record Mouse
      getPosition: function(): integer, integer
      isDown: function(button: integer): boolean
      setVisible: function(show: boolean)
   end

   record Timer
      getFPS: function(): integer
      getTime: function(): number
      getDelta: function(): number
   end

   record Window
      setFullscreen: function(on: boolean): boolean, string
      getFullscreen: function(): boolean
   end

   record Event
      quit: function()
   end

   record Source
      play: function(self: Source): boolean, string
      stop: function(self: Source)
      setVolume: function(self: Source, v: number)
      getVolume: function(self: Source): number
      setLooping: function(self: Source, on: boolean) -- streams only
      isLooping: function(self: Source): boolean
      isPlaying: function(self: Source): boolean
   end

   -- game.audio.newSfx's fields; the envelope fields default to 5 ms, 0, 50 ms, 1.
   record SfxOptions
      wave: string -- "square" (default), "sine", "triangle" or "noise"
      freq: number
      to: number
      length: number
      volume: number
      attack: number
      decay: number
      release: number
      sustain: number
   end

   record Audio
      beep: function(): boolean
      newSource: function(path: string, type: string): Source -- type: "static" or "stream"
      newSfx: function(opts?: SfxOptions): Source
      newTune: function(mml: string): Source
      setMusicVolume: function(v: number)
      pause: function(on: boolean)
   end

   run: function()
   graphics: Graphics
   keyboard: Keyboard
   mouse: Mouse
   timer: Timer
   window: Window
   event: Event
   audio: Audio
end

return game
