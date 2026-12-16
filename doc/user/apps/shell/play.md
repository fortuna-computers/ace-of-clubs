# play

Play WAV, MP3, XM and MOD files.

## Synopsis

```
play [-q] file...
```

## Description

Plays each file in turn through the audio output; the master volume applies
(see [volume](volume.md)). Before each file it prints a line such as
`song.wav: 44100 Hz, 16-bit, stereo, 3:25` (for an MP3, `song.mp3: 44100 Hz, MP3 128 kbps, stereo, 3:25`; for a MOD, `song.mod: MOD, 4 channels, 2:31`; for an XM, `song.xm: XM, 8 channels, 3:12`;
a `~` before the length, as in `~3:25`, means it is an estimate, which happens with an MP3
that has no frame count). The format is found from the file's first bytes, not its name. When the output is a terminal it
also shows a progress line, `1:02 / 3:25`, updated each second.

Formats, rates and limits are those of the readers: see
[audiofile.h](../../../developer/audiofile.md), [wav.h](../../../developer/wav.md) and
[mp3.h](../../../developer/mp3.md). The output is at most stereo; files with
more channels are narrowed.

## Options

| Option | Meaning |
|---|---|
| `-q` | quiet: no info line, no progress line |

## Keys

When the input is a terminal:

| Key | Action |
|---|---|
| space | pause and resume (sound stops after up to 0.2 s) |
| left, right | seek 5 seconds back or forward (the old 0.2 s still plays) |
| `n` | next file |
| `q` | quit |
| Ctrl-C | quit, like `q` |

## Exit status

0 when every file played (or you quit), 1 if a file could not be played
(`play: name: not an audio file`, `unsupported format`, `audio busy`, `no audio`, or the
system's message; with no audio at all `play` stops at once), 2 for a usage error
(`usage: play [-q] file...`).

## Examples

```sh
play /sys/tests/tone.wav
play -q /sd/music/*.wav
```

See also: [beep](beep.md), [ace/audio.h](../../../developer/ace/ace-audio.md).
