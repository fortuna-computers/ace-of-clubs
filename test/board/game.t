# Game library (task 9.17a): gametest starts /sys/wm/wm itself (its log in a
# file) and checks, against the real WM: game_open (ENOENT with no WM, then
# a fixed 320x240 window titled as asked, EISCONN twice), a frame with every
# draw call accepted (no error event), image upload, size and free (the
# client's slot count), bad FVB and missing files, game_scroll (0, no error event),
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
