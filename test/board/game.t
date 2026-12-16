# Game library (task 9.17a): gametest starts /sys/wm/wm itself (its log in a
# file) and checks, against the real WM: game_open (ENOENT with no WM, then
# a fixed 320x240 window titled as asked, EISCONN twice), a frame with every
# draw call accepted (no error event), image upload, size and free (the
# client's slot count), sound (bad wave EINVAL, a slide, 17 held sfx, pause; 9.17h1), bad FVB and missing files, game_scroll (0, no error event),
# game_run at 60 fps for 2 s (120 +- 10 updates, game_fps >= 50), 1 s minimized (50-70 updates), and nothing
# left after game_close. The loop math, input and command bytes are
# host-tested in sdk/game/test/ (with the card backend over a socket); gamedemo is for checks by hand.
% needs card
% timeout 60

# Full screen with no WM (task 9.17e1): the card opened directly, 1 s of
# frames, then the card is back in terminal mode (sh answers below).
$ /sys/tests/gametest nowm
~ gametest nowm: \d+ passed, 0 failed

$ /sys/tests/winsize
~ \d+ rows, \d+ columns

# Under the WM: also full screen, game_fps >= 55 (the figure is printed) and
# the WM answering after the card is given back.
$ /sys/tests/gametest
...
~ gametest: \d+ passed, 0 failed

# --- the card is in terminal mode again: it answers the size request
$ /sys/tests/winsize
~ \d+ rows, \d+ columns

# --- The runner /sys/wm/game (task 9.17g2): `game PATH` runs a Lua game with no
# game.run() in the script. Arguments and paths first (no WM needed).
$ game
usage: game PATH
? 2
$ game /nonexistent
~ game: cannot open: /nonexistent: .*
? 2
$ game /sys/tests
~ game: no main.lua or main.tl in: /sys/tests
? 2
$ game /sys/lualib/game.d.tl
~ game: a declaration file can't run: .*
? 2

# --- under the WM: a game that quits from update exits 0; an error in update
# prints the message and a traceback and exits 1
$ lua -e 'P = require("posix") f = P.open("wm.log", "w") w = P.spawn({"/sys/wm/wm"}, {stderr = f}) io.open("wm.pid", "w"):write(w) for i = 1, 50 do if P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") ~= nil)'
true
$ game /sys/tests/gamequit
$ echo $?
0
$ game /sys/tests/gamequittl
$ echo $?
0
$ game /sys/tests/gameerrtl
...
~ .*main.tl:5:.*
...
? 1
$ game /sys/tests/gameerr
...
~ .*gameerr: boom
...
? 1
$ lua -e 'P = require("posix") P.kill(tonumber(io.open("wm.pid"):read("a")), 15) for i = 1, 50 do if not P.stat("/mq/wm") then break end P.sleep(0.1) end print(P.stat("/mq/wm") == nil)'
true

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
