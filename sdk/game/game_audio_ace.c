// The audio backend over the kernel's audio calls (game_audio_backend.h).
#include "game_audio_backend.h"

bool ga_threaded(void) { return true; }
int ga_beep(void) { return ace_beep(); }

int ga_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level)
{
    return ace_synth_play(prio, wave, env, hz, level);
}

int ga_synth_set(int handle, uint32_t hz, int level)
{
    return ace_synth_set(handle, hz, level);
}

int ga_synth_release(int handle)
{
    return ace_synth_release(handle);
}
