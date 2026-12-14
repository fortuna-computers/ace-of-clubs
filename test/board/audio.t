# Sound (task 11.3a): the beep program over <ace/audio.h>. That it sounds is
# a check by hand; test_kshell.py's test_audio_beep counts the mixer's blocks.

$ beep
$ echo $?
0
$ beep x
usage: beep
? 2
