// The game library's fake backend (fake_backend.h).
#include "fake_backend.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define SLOTS 1024
#define QUEUE 64

static uint8_t *drawn;
static size_t ndrawn;
static int batches;
static wm_event queue[QUEUE];
static int qhead, qlen;
static int64_t now;
static bool slot_used[SLOTS];
static int uploads[SLOTS];
static int event_err;

void fake_reset(void)
{
    free(drawn);
    drawn = NULL;
    ndrawn = 0;
    batches = 0;
    qhead = qlen = 0;
    now = 0;
    memset(slot_used, 0, sizeof slot_used);
    memset(uploads, 0, sizeof uploads);
    event_err = 0;
}

const uint8_t *fake_drawn(size_t *n)
{
    *n = ndrawn;
    return drawn;
}

int fake_batches(void)
{
    return batches;
}

void fake_push(const wm_event *ev)
{
    queue[(qhead + qlen++) % QUEUE] = *ev;
}

void fake_advance(int64_t us)
{
    now += us;
}

int fake_uploads(int slot)
{
    return uploads[slot];
}

int fake_slots_live(void)
{
    int n = 0;
    for (int i = 0; i < SLOTS; i++)
        n += slot_used[i];
    return n;
}

void fake_fail_events(int err)
{
    event_err = err;
}

int gb_open(const char *title, int w, int h)
{
    (void)title;
    (void)w;
    (void)h;
    return 0;
}

void gb_close(void)
{
}

int gb_draw(const uint8_t *bytes, size_t n)
{
    if (n > WM_BATCH_MAX) {
        errno = EMSGSIZE;
        return -1;
    }
    drawn = realloc(drawn, ndrawn + n);
    memcpy(drawn + ndrawn, bytes, n);
    ndrawn += n;
    batches++;
    return 0;
}

int gb_image_alloc(void)
{
    for (int i = 0; i < SLOTS; i++) {
        if (!slot_used[i]) {
            slot_used[i] = true;
            return i;
        }
    }
    errno = ENOSPC;
    return -1;
}

int gb_image_free(int slot)
{
    slot_used[slot] = false;
    return 0;
}

int gb_upload(int slot, const void *fvb, size_t n)
{
    (void)fvb;
    (void)n;
    uploads[slot]++;
    return 0;
}

int gb_event_next(wm_event *ev, int timeout_ms)
{
    if (event_err) {
        errno = event_err;
        return -1;
    }
    if (qlen == 0) {
        if (timeout_ms > 0)
            now += (int64_t)timeout_ms * 1000;
        return 0;
    }
    *ev = queue[qhead];
    qhead = (qhead + 1) % QUEUE;
    qlen--;
    return 1;
}

int64_t gb_now_us(void)
{
    return now;
}
