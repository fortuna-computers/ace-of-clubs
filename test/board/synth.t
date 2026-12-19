# Synthesizer (task 11.3b2): synthtest checks the ace_synth_* calls (bad
# arguments, handles, priorities and stealing, notes that end alone, EPERM
# from another process). That it sounds right is a check by hand
# (`synthtest play`). The exit cleanup is test_kshell.py's test_synth_exit_cleanup.
% timeout 30

$ /sd/tests/synthtest
...
~ synthtest: \d+ passed, 0 failed
$ /sd/tests/synthtest child 3
FAIL child: expected EPERM, errno 22
? 1
$ /sd/tests/synthtest x
usage: synthtest [child H | hold | play]
? 2
