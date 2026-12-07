# Window manager (task 9.0.3): wmtest starts /sys/wm itself (its log in a
# file, since sh has no 2>) and checks connecting, windows, drawing batches,
# ownership, slots, uploads, cleanup after a killed, half-done or hung
# client, `wm list`, popups, and clients after the WM is killed. Then sh's
# screen is back.
% needs card
% timeout 90

$ wm list
wm: can't reach the window manager: No such file or directory
? 1
$ /sys/tests/wmtest
...
~ wmtest: \d+ passed, 0 failed

# --- the card is in terminal mode again: it answers the size request
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
$ ls /mq
