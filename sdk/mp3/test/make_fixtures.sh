#!/bin/sh
# Makes the host test's MP3 fixtures with the PC's ffmpeg (libmp3lame). Run it
# by hand from anywhere; the results are checked in, so ffmpeg is not a
# build dependency.
set -e
cd "$(dirname "$0")"
Q="-loglevel error -y"
ffmpeg $Q -f lavfi -i "sine=frequency=1000:duration=0.5:sample_rate=44100,volume=4" -ac 2 -b:a 128k -write_xing 0 cbr_stereo.mp3
ffmpeg $Q -f lavfi -i "sine=frequency=1000:duration=0.5:sample_rate=44100,volume=4" -ac 2 -b:a 128k cbr_info.mp3
ffmpeg $Q -f lavfi -i "sine=frequency=1000:duration=0.5:sample_rate=44100,volume=4" -ac 1 -q:a 4 vbr_xing.mp3
ffmpeg $Q -f lavfi -i "sine=frequency=1000:duration=0.5:sample_rate=22050,volume=4" -ac 1 -b:a 32k mpeg2.mp3
ffmpeg $Q -f lavfi -i "sine=frequency=1000:duration=0.5:sample_rate=44100,volume=4" -ac 2 -b:a 128k \
       -id3v2_version 3 -write_id3v1 1 -metadata title=Test id3.mp3
