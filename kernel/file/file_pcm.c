// PCM stream files: an fd on an audio stream (audio.h), from ace_pcm_open.
// The stream keeps the samples; the file adds blocking (a semaphore the
// mixer's space hook gives, waited in 100 ms steps that ask the wait check,
// like a pipe's), O_NONBLOCK and poll.
#include "file_own.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>

#include "audio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define WAIT_STEP pdMS_TO_TICKS(100)

// Called by the mixer when room opens up: wake a blocked writer and any poller.
static void space_hook(void *arg)
{
    file_t *f = arg;
    xSemaphoreGive((SemaphoreHandle_t)f->u.pcm.space);
    file_poll_wake();
}

static ssize_t pcm_write(file_t *f, const void *buf, size_t len)
{
    const uint8_t *p = buf;
    size_t done = 0;
    for (;;) {
        if (!file_wait_go_on())
            return done > 0 ? (ssize_t)done : -EINTR;
        done += audio_pcm_write(f->u.pcm.s, p + done, len - done);
        if (done == len)
            return (ssize_t)len;
        if (__atomic_load_n(&f->u.pcm.flags, __ATOMIC_RELAXED) & O_NONBLOCK)
            return done > 0 ? (ssize_t)done : -EAGAIN;
        xSemaphoreTake((SemaphoreHandle_t)f->u.pcm.space, WAIT_STEP);
    }
}

static ssize_t pcm_read(file_t *f, void *buf, size_t len)
{
    (void)f;
    (void)buf;
    (void)len;
    return -EBADF;
}

static off_t pcm_lseek(file_t *f, off_t offset, int whence)
{
    (void)f;
    (void)offset;
    (void)whence;
    return -ESPIPE;
}

static int pcm_close(file_t *f)
{
    audio_pcm_set_space_hook(f->u.pcm.s, NULL, NULL);   // before the semaphore goes
    audio_pcm_close(f->u.pcm.s);
    // The mixer copies the hook out of its lock and calls it outside: one that
    // copied it just before we cleared it may still be running. It does two
    // non-blocking calls, so a short sleep lets it finish before f goes away.
    vTaskDelay(pdMS_TO_TICKS(20));
    vSemaphoreDelete((SemaphoreHandle_t)f->u.pcm.space);
    return 0;
}

static int pcm_stat(file_t *f, struct stat *st)
{
    (void)f;
    st->st_mode = S_IFCHR | 0222;
    st->st_size = 0;
    st->st_nlink = 1;
    return 0;
}

static short pcm_poll(file_t *f)
{
    return audio_pcm_space(f->u.pcm.s) >= AUDIO_PCM_FRAMES / 4 ? POLLOUT : 0;
}

static int pcm_flags(const file_t *f)
{
    return O_WRONLY | (__atomic_load_n(&f->u.pcm.flags, __ATOMIC_RELAXED) & O_NONBLOCK);
}

static void pcm_set_nonblock(file_t *f, bool on)
{
    if (on)
        __atomic_or_fetch(&f->u.pcm.flags, O_NONBLOCK, __ATOMIC_RELAXED);
    else
        __atomic_and_fetch(&f->u.pcm.flags, ~O_NONBLOCK, __ATOMIC_RELAXED);
}

static const file_ops_t pcm_ops = {
    .read = pcm_read, .write = pcm_write, .lseek = pcm_lseek,
    .close = pcm_close, .stat = pcm_stat, .poll = pcm_poll,
    .flags = pcm_flags, .set_nonblock = pcm_set_nonblock, .tty = false,
};

int file_open_pcm(audio_pcm_t *s, file_t **out)
{
    SemaphoreHandle_t space = xSemaphoreCreateBinary();
    if (space == NULL)
        return -ENOMEM;
    file_t *f = file_new(&pcm_ops);
    if (f == NULL) {
        vSemaphoreDelete(space);
        return -ENOMEM;
    }
    f->u.pcm.s = s;
    f->u.pcm.flags = 0;
    f->u.pcm.space = space;
    audio_pcm_set_space_hook(s, space_hook, f);
    *out = f;
    return 0;
}
