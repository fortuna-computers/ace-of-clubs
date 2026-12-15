// The Ace of Clubs calls of <ace/audio.h>: the mixer's sound sources for
// programs (kernel/audio.h): the beep (11.3a), the synthesizer (11.3b) and
// PCM streams (11.3c).
#include <errno.h>
#include <stddef.h>

#include "audio.h"
#include "file.h"
#include "proc_fd.h"
#include "proc_own.h"
#include "proc.h"
#include <ace/audio.h>

int proc_ace_beep(void)
{
    esp_err_t err = audio_beep();
    if (err == ESP_ERR_INVALID_STATE) {   // the mixer did not start
        errno = ENODEV;
        return -1;
    }
    return 0;
}

int proc_ace_audio_volume(void)
{
    int v = audio_get_volume();
    if (v < 0) {
        errno = ENODEV;
        return -1;
    }
    return v;
}

int proc_ace_audio_set_volume(int v)
{
    esp_err_t err = audio_set_volume(v);
    if (err == ESP_ERR_INVALID_ARG) {
        errno = EINVAL;
        return -1;
    }
    if (err != ESP_OK) {   // ESP_ERR_INVALID_STATE: the mixer did not start
        errno = ENODEV;
        return -1;
    }
    return 0;
}

int proc_ace_audio_speaker(void)
{
    int on = audio_get_speaker();
    if (on < 0) {
        errno = ENODEV;
        return -1;
    }
    return on;
}

int proc_ace_audio_set_speaker(int on)
{
    if (on != 0 && on != 1) {
        errno = EINVAL;
        return -1;
    }
    if (audio_set_speaker(on == 1) != ESP_OK) {   // the mixer did not start
        errno = ENODEV;
        return -1;
    }
    return 0;
}

_Static_assert(sizeof(ace_adsr_t) == sizeof(synth_adsr_t) &&
               offsetof(ace_adsr_t, sustain) == offsetof(synth_adsr_t, sustain) &&
               offsetof(ace_adsr_t, release_ms) == offsetof(synth_adsr_t, release_ms),
               "ace_adsr_t and synth_adsr_t share a layout");
_Static_assert(ACE_SYNTH_CHANNELS == 16, "synthesizer channels");

// The kernel calls return a handle or result >= 0, or -errno.
static int errno_result(int r)
{
    if (r < 0) {
        errno = -r;
        return -1;
    }
    return r;
}

int proc_ace_synth_play(int prio, int wave, const ace_adsr_t *env, uint32_t hz, int level)
{
    return errno_result(synth_play(proc_self(), prio, wave, (const synth_adsr_t *)env, hz, level));
}

int proc_ace_synth_set(int handle, uint32_t hz, int level)
{
    return errno_result(synth_set(proc_self(), handle, hz, level));
}

int proc_ace_synth_release(int handle)
{
    return errno_result(synth_release(proc_self(), handle));
}

// A PCM output stream as an fd (file_pcm.c); like proc_mq_open.
int proc_ace_pcm_open(uint32_t rate, int bits, int channels)
{
    audio_pcm_t *s;
    esp_err_t err = audio_pcm_open(rate, bits, channels, &s);
    if (err != ESP_OK) {
        errno = err == ESP_ERR_INVALID_ARG ? EINVAL
              : err == ESP_ERR_NOT_FOUND ? EBUSY : ENODEV;
        return -1;
    }
    file_t *f;
    int e = file_open_pcm(s, &f);
    if (e != 0) {
        audio_pcm_close(s);
        errno = -e;
        return -1;
    }
    proc_rec_t *rec = proc_lock_self();
    int fd = rec != NULL ? proc_fd_add(rec->fds, f) : -ESRCH;
    proc_unlock();
    if (fd < 0) {
        file_close(f);
        errno = -fd;
        return -1;
    }
    return fd;
}
