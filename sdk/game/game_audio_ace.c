// The audio backend over the kernel's audio calls (game_audio_backend.h).
#include "game_audio_backend.h"

#include <errno.h>
#include <unistd.h>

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

static int pcm_fd = -1;

int ga_pcm_open(void)
{
    pcm_fd = ace_pcm_open(44100, 16, 2);
    return pcm_fd < 0 ? -1 : 0;
}

int ga_pcm_write(const int16_t *frames, size_t nframes)
{
    const char *p = (const char *)frames;
    size_t left = nframes * 4;
    while (left > 0) {
        ssize_t n = write(pcm_fd, p, left);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += n;
        left -= (size_t)n;
    }
    return 0;
}

void ga_pcm_close(void)
{
    if (pcm_fd >= 0)
        close(pcm_fd);
    pcm_fd = -1;
}
