# Example: sound

Two ways to make a sound. A **synth note** is a tone the system makes for you:
give it a wave, a pitch and a level, change the pitch while it plays, release it.
A **PCM stream** is a file descriptor you write samples to, as you would to a
file: for a sound you compute yourself, or one you read from a file (see the
[audio file reader](../audiofile.md)). The kernel mixes both with the system's
beeps and the master volume (see [`volume`](../../user/apps/shell/volume.md)). See
[ace/audio.h](../ace/ace-audio.md).

Usage: `sound`. It plays a falling note, then half a second of a 440 Hz tone.

## Example

C:

```c
#include <ace/audio.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    // A synth note: a square wave that falls from 1200 to 300 Hz.
    ace_adsr_t env = { .attack_ms = 5, .decay_ms = 300, .release_ms = 50, .sustain = 0 };
    int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &env, 1200, 30);
    if (h < 0) {
        perror("synth");
        return 1;
    }
    for (int hz = 1200; hz >= 300; hz -= 100) {
        ace_synth_set(h, hz, 30);
        usleep(30000);
    }
    ace_synth_release(h);

    // A PCM stream: 8000 Hz, 16 bits, mono. write blocks while the buffer is full.
    int fd = ace_pcm_open(8000, 16, 1);
    if (fd < 0) {
        perror("pcm");
        return 1;
    }
    int16_t buf[800];
    for (int block = 0; block < 5; block++) {
        for (int i = 0; i < 800; i++)
            buf[i] = (int16_t)(8000 * sin(2 * M_PI * 440 * (block * 800 + i) / 8000));
        if (write(fd, buf, sizeof buf) < 0) {
            perror("write");
            break;
        }
    }
    close(fd);   // returns at once; what is queued plays out
    return 0;
}
```

Lua:

```lua
local ace = require "ace"
local posix = require "posix"

-- A synth note: a square wave that falls from 1200 to 300 Hz.
local h = assert(ace.synth_play("square", 1200, 30, {decay = 300, sustain = 0}))
for hz = 1200, 300, -100 do
  ace.synth_set(h, hz, 30)
  posix.sleep(0.03)
end
ace.synth_release(h)

-- A PCM stream: 8000 Hz, 16 bits, mono.
local fd = assert(ace.pcm_open(8000, 16, 1))
for block = 0, 4 do
  local samples = {}
  for i = 1, 800 do
    local t = block * 800 + i - 1
    samples[i] = string.pack("<i2", math.floor(8000 * math.sin(2 * math.pi * 440 * t / 8000)))
  end
  assert(posix.write(fd, table.concat(samples)))
end
posix.close(fd)
```
