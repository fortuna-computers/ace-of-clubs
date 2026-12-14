# Game library (task 9.17a): gametest starts /sys/wm/wm itself (its log in a
# file) and checks, against the real WM: game_open (ENOENT with no WM, then
# a fixed 320x240 window titled as asked, EISCONN twice), a frame with every
# draw call accepted (no error event), image upload, size and free (the
# client's slot count), bad FVB and missing files, game_scroll's ENOTSUP,
# game_run at 60 fps for 2 s (120 +- 10 updates, game_fps > 0), and nothing
# left after game_close. The loop math, input and command bytes are
# host-tested in sdk/game/test/; gamedemo is for checks by hand.
% needs card
% timeout 30

$ /sys/tests/gametest
...
~ gametest: \d+ passed, 0 failed

# --- the card is in terminal mode again: it answers the size request
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
