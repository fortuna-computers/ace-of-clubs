# Pseudo-terminals (task 15.3): ptytest (openpty, both sides, echo and line
# editing, Ctrl-C and Ctrl-D, window size, hang-up both ways, flow control,
# the limits, sh on a pty, no child left behind). Then the UART terminal
# still works. No card needed.
% timeout 60

$ /sys/tests/ptytest
...
~ ptytest: \d+ passed, 0 failed

# --- the UART terminal is unharmed
$ echo round trip
round trip
