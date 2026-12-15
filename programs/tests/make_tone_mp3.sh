#!/bin/sh
# Makes the MP3 fixtures tone.mp3 (1 s mono 64 kbit/s) and tone128.mp3 (3 s
# stereo 128 kbit/s), 440 Hz sines, for mp3smoke (11.11a) and audio.t.
# Run once by hand on the PC, in this folder: ffmpeg is a host tool, not a
# build dependency. The outputs are checked in.
set -e
ffmpeg -y -loglevel error -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=1" \
    -ac 1 -c:a libmp3lame -b:a 64k tone.mp3
ffmpeg -y -loglevel error -f lavfi -i "sine=frequency=440:sample_rate=44100:duration=3" \
    -ac 2 -c:a libmp3lame -b:a 128k tone128.mp3
