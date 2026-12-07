# Graphics card protocol (task 9.0.1): gputest's checks (open rules, echo
# and info, poll, a big write, frame pacing, two writers, the card back in
# terminal mode after the last close, a crash and a kill), then sh's screen
# still answering.
% needs card
% timeout 60

$ /sys/tests/gputest
...
~ gputest: \d+ passed, 0 failed

# --- the card is in terminal mode again: it answers the size request
$ /sys/tests/winsize
~ \d+ rows, \d+ columns
$ echo still here
still here
