-- game.audio: Sources over the Sound calls, seen through the fake audio backend.
local game = require 'game'
local A = game.audio
local function raises(pattern, f, ...)
  local ok, err = pcall(f, ...)
  assert(not ok, 'expected an error matching ' .. pattern)
  assert(tostring(err):find(pattern, 1, true), 'error was: ' .. tostring(err))
end

-- A tiny WAV (16-bit mono 8 kHz, 80 samples) for the static sample.
local wav = os.tmpname()
do
  local n = 80
  local f = assert(io.open(wav, 'wb'))
  f:write('RIFF', string.pack('<I4', 36 + n * 2), 'WAVEfmt ', string.pack('<I4I2I2I4I4I2I2', 16, 1, 1, 8000, 16000, 2, 16))
  f:write('data', string.pack('<I4', n * 2), string.rep('\0\1', n))
  f:close()
end

local function kinds()
  local t = {}
  for _, c in ipairs(fake.audio_calls()) do t[#t + 1] = c.kind end
  return table.concat(t, ',')
end

local step = 0
game.update = function()
  step = step + 1
  if step ~= 1 then
    if step == 2 then game.event.quit() end
    return
  end

  -- Argument errors.
  raises('bad argument', A.newSource, wav)                      -- the type is required
  raises('invalid option', A.newSource, wav, 'loud')
  raises('/nonexistent.wav', A.newSource, '/nonexistent.wav', 'static')
  raises('mml:', A.newTune, 'o9c')
  raises("invalid option 'saw'", A.newSfx, { wave = 'saw' })
  raises('freq', A.newSfx, { freq = 5 })
  raises('volume', A.newSfx, { volume = 2 })

  -- beep
  assert(A.beep() == true and kinds() == 'beep')

  -- sfx: a note per :play, overlapping; volume applies to the next one
  fake.reset()
  local s = A.newSfx { wave = 'sine', freq = 880, to = 440, length = 0.2, volume = 0.5 }
  assert(s:getVolume() == 0.5 and not s:isPlaying())
  assert(s:play() == true and s:isPlaying())
  local c = fake.audio_calls()
  assert(#c == 1 and c[1].kind == 'play' and c[1].hz == 880 and c[1].level == 50 and c[1].wave == 1)
  s:setVolume(1)
  s:play()
  c = fake.audio_calls()
  assert(#c == 2 and c[2].kind == 'play' and c[2].level == 100)
  s:stop()
  c = fake.audio_calls()
  assert(c[#c].kind == 'release' and c[#c].handle == c[2].handle)
  assert(not s:isPlaying())
  raises('looping needs a stream source', s.setLooping, s, true)

  -- a held sfx plays until stopped
  local h = A.newSfx { freq = 220, length = 0 }
  h:play()
  assert(h:isPlaying())
  h:stop()
  assert(not h:isPlaying())

  -- static sample
  local snd = A.newSource(wav, 'static')
  raises('looping needs a stream source', snd.setLooping, snd, true)
  assert(snd:play() == true and snd:isPlaying() == false)
  snd:stop()
  snd = nil

  -- streams: a tune replaces the other music
  local t1, t2 = A.newTune('t120 o4 cdef'), A.newTune('o4 g4')
  t1:setLooping(true)
  assert(t1:isLooping() and not t2:isLooping())
  assert(t1:play() == true and t1:isPlaying() and not t2:isPlaying())
  t2:play()
  assert(t2:isPlaying() and not t1:isPlaying())
  t1:stop()                         -- not the current music: no effect
  assert(t2:isPlaying())
  t2:stop()
  assert(not t2:isPlaying())

  -- a music file that is missing fails at :play, not at creation
  local m = A.newSource('/nonexistent.mp3', 'stream')
  local ok, err = m:play()
  assert(ok == nil and type(err) == 'string', tostring(err))

  A.setMusicVolume(0.5)
  A.pause(true)
  A.pause(false)
  collectgarbage()
end
game.run()
os.remove(wav)
