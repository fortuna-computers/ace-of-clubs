# Plan: game audio, part 5: Lua `game.audio` (9.17h5)

After 9.17g1 (`game.so`, [`game-lua.md`](game-lua.md)) and 9.17h1-h4 (the whole C Sound API exists).

## Goal

`game.audio` in `game.so`, in LÖVE's shapes: Sources with `:play/:stop/:setVolume/:setLooping` over the C calls.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game audio (9.17h)" (Lua). What the code needs beyond it:

- `game.audio.beep()` → `true`, or `nil, message`.
- `game.audio.newSource(path, "static")` → a static Source over `game_sound_load` (error naming the path on failure); `"stream"` → a stream Source that only remembers the path (`game_music_file` at `:play()`). The type argument is required (LÖVE requires it too).
- `game.audio.newTune(mml)` → a stream Source over `game_music_mml` (parsed at creation, so a bad tune raises here with the `mml:` message: call the C parser once to validate).
- `game.audio.newSfx{wave = "square"|"sine"|"triangle"|"noise", freq = Hz, to = Hz, length = seconds (0 or nil = held), volume = 0-1, attack/decay/release = seconds, sustain = 0-1}` → a static Source over `game_sfx_play`; defaults `square`, 440, no slide, 0.1 s, 1.0, the synth envelope.
- Source methods: `:play()` (static: a new voice/note each call, overlapping like LÖVE's clones; stream: starts the music, replacing any other), `:stop()` (static sfx: releases its last note; static sample: no-op except `game_sound_free` on GC; stream: `game_music_stop` if it is the current music), `:setVolume(0-1)` (static: used by the next `:play`; stream: `game_music_level`), `:getVolume()`, `:setLooping(b)` (stream only; static: error "looping needs a stream source"), `:isPlaying()` (stream: `game_music_playing` and current; static sfx: its last handle still live; sample: false, documented). `game.audio.setMusicVolume(v)`, `game.audio.pause(on)`.
- Files: `programs/lualib/game.so/lgame_audio.c`; Source userdata with `__gc` (frees sound handles).

## Steps

1. `lgame_audio.c`, registered by `lgame.c`.
2. Host tests: Lua scripts in `programs/lualib/game.so/test/` over the fake audio backend (`sdk/game/test/fake_audio.c`).
3. Board: `programs/tests/gamelua.lua` gains audio checks (beep true; a tune Source plays and `isPlaying` true; a bad tune errors; a missing static file errors); `gamelua.t`.
4. Docs: `doc/game/lua.md` "game.audio" (and drop "no audio" from its list of differences from LÖVE; list the real ones: `newSfx`/`newTune` are ours, no positional audio, no `love.sound`).
5. Code map; COVERAGE.
6. `make test`, `BOARD_TEST_ARGS="gamelua" make board-test`. TASKS.md: h5 done; delete this plan.

## Tests

- Host: `newSfx{freq=880, to=440, length=0.2}` → `:play()` reaches `game_sfx_play` with hz 880, hz_end 440, ms 200; bad wave name → error; `newSource(p)` without type → error; static `:setLooping` → error; stream `:play()` then another stream's `:play()` → the first `isPlaying` false; `newTune("o9c")` → error with the `mml:` text; `setVolume(0.5)` → level 50; GC of a static sample frees its handle.
- Board and by hand: as step 3; a Lua game with sound plays.

## Open

- Nothing provisional.
