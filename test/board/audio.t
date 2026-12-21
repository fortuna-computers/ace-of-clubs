# Sound (task 11.3a): the beep program over <ace/audio.h>. That it sounds is
# a check by hand; test_kshell.py's test_audio_beep counts the mixer's blocks.

$ beep
$ echo $?
0
$ beep x
usage: beep
? 2

# PCM streams (task 11.3c2): pcmtest checks ace_pcm_open (that it sounds is
# a check by hand: pcmtest tone).

% timeout 30

$ /sd/tests/pcmtest
...
~ pcmtest: \d+ passed, 0 failed
$ /sd/tests/pcmtest x
usage: pcmtest [tone]
? 2

# Master volume (task 11.3d). The last two checks wait for the deferred save.

$ volume 30
$ volume
30
$ volume +5
$ volume
35
$ volume -50
$ volume
0
$ volume +200
$ volume
100
$ volume 101
volume: Invalid argument
? 1
$ volume x
usage: volume [N|+N|-N|speaker [on|off]]
? 2
$ volume 1 2
usage: volume [N|+N|-N|speaker [on|off]]
? 2
$ volume 40
$ lua /sd/tests/bt.lua wait-file /sd/var/volume 40
$ cat /sd/var/volume
40
$ volume 50

# Speaker switch (task 11.8a). The battery leaves the speaker on.

$ volume speaker
on
$ volume speaker off
$ volume speaker
off
$ lua /sd/tests/bt.lua wait-file /sd/var/speaker off
$ cat /sd/var/speaker
off
$ volume speaker on
$ volume speaker
on
$! volume speaker maybe
usage: volume [N|+N|-N|speaker [on|off]]
? 2
$! volume speaker on x
usage: volume [N|+N|-N|speaker [on|off]]
? 2

# play (task 11.10b): that it sounds is a check by hand.

$ play -q /sys/demos/tone.wav
$ echo $?
0
$ play -q /sd/tests/tone.mp3
$ echo $?
0
$ play -q /sd/tests/tone.mod
$ echo $?
0
$ play /sd/tests/tone.xm | cat
/sd/tests/tone.xm: XM, 2 channels, 0:01
$ echo $?
0
$ play -q /nope.wav
play: /nope.wav: No such file or directory
? 1
$ play -q /sd/tests/hello.txt
play: /sd/tests/hello.txt: not an audio file
? 1
$ play
usage: play [-q] file...
? 2
