# The Lua binding of the game library (task 9.17g1): /sys/tests/gamelua.lua starts
# /sys/wm/wm itself and checks `require 'game'` on the board (the module, the
# library and the symbol check), a game with conf/load/update/draw running 1.5 s
# in a window with an image and a quad, and the switch to full screen and back.
# The behavior is host-tested (programs/lualib/game.so/test/).
% needs card
% timeout 60

$ lua /sys/tests/gamelua.lua
...
~ gamelua: \d+ passed, 0 failed

# --- the card is in terminal mode again
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
