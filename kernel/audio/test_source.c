// A 440 Hz square wave for one second, to prove the mixer on the board
// (kshell `audio mixtest`). Not an API: programs get sound from beep/synth/PCM.
#include "audio_test.h"

#define AMPLITUDE 2000

static volatile uint32_t frames_left;   // set by audio_test_arm, counted down by the mixer task
static uint32_t phase;

bool audio_test_fill(int32_t *acc, size_t nframes)
{
    uint32_t left = frames_left;
    if (left == 0)
        return false;
    size_t n = nframes < left ? nframes : left;
    for (size_t i = 0; i < n; i++) {
        int32_t v = phase < AUDIO_RATE / 2 ? AMPLITUDE : -AMPLITUDE;
        phase += 440;
        if (phase >= AUDIO_RATE) phase -= AUDIO_RATE;
        acc[2 * i] += v;
        acc[2 * i + 1] += v;
    }
    frames_left = left - n;
    return true;
}

void audio_test_arm(void)
{
    phase = 0;
    frames_left = AUDIO_RATE;
    audio_wake();
}
