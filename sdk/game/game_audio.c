// The game library's audio thread (task 9.17h1): every 5 ms it calls the
// pure step of each sound kind (so far the synth effects, game_sfx.c) under
// the mutex the game's calls also take. Started by game_open, joined by
// game_close. The host tests don't start it (ga_threaded() is false): they
// call gaudio_step with times they choose.
#include "game_internal.h"
#include "game_audio_backend.h"

#include <pthread.h>
#include <stdio.h>
#include <time.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static bool is_open;
static bool thread_on;
static volatile bool stop;
static pthread_t thread;

void gaudio_lock(void) { pthread_mutex_lock(&mu); }
void gaudio_unlock(void) { pthread_mutex_unlock(&mu); }
bool gaudio_is_open(void) { return is_open; }

void gaudio_step(int64_t now_us)
{
    gsfx_step(now_us);
    gmusic_step(now_us);
}

static void *audio_main(void *arg)
{
    (void)arg;
    while (!stop) {
        gaudio_lock();
        gaudio_step(gb_now_us());
        gaudio_unlock();
        struct timespec ts = { 0, 5 * 1000000 };
        nanosleep(&ts, NULL);
    }
    return NULL;
}

void gaudio_open(void)
{
    gaudio_lock();
    is_open = true;
    gsfx_reset();
    gmusic_reset();
    gaudio_unlock();
    if (ga_threaded()) {
        stop = false;
        if (pthread_create(&thread, NULL, audio_main, NULL) == 0)
            thread_on = true;
        else
            fprintf(stderr, "game: audio: cannot start the thread\n");
    }
}

void gaudio_close(void)
{
    if (thread_on) {
        stop = true;
        pthread_join(thread, NULL);
        thread_on = false;
    }
    gaudio_lock();
    gsfx_release_all();
    gmusic_release_all();
    is_open = false;
    gaudio_unlock();
}

void game_audio_pause(bool on)
{
    gaudio_lock();
    if (is_open) {
        if (on)
            gsfx_release_all();
        gmusic_pause(on);
    }
    gaudio_unlock();
}
