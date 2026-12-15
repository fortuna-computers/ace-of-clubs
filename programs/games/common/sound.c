#include "sound.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static bool muted;
static bool paused;
static bool logged;     // an sfx error was logged already

static void apply(void)
{
    game_audio_pause(paused || muted);
}

void snd_sfx(const game_sfx *s)
{
    if (muted || paused)
        return;
    if (game_sfx_play(s) < 0 && !logged) {
        logged = true;
        fprintf(stderr, "games: sound: %s (further errors not logged)\n", strerror(errno));
    }
}

static void tune(const char *mml, bool loop)
{
    if (game_music_mml(mml, loop) < 0 && errno != EBADF)
        fprintf(stderr, "games: tune: %s\n", strerror(errno));
}

void snd_tune(const char *mml)
{
    tune(mml, true);
}

void snd_tune_once(const char *mml)
{
    tune(mml, false);
}

void snd_stop_tune(void)
{
    game_music_stop();
}

void snd_toggle_mute(void)
{
    muted = !muted;
    apply();
}

void snd_pause(bool p)
{
    paused = p;
    apply();
}

bool snd_muted(void)
{
    return muted;
}
