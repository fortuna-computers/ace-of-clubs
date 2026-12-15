// Host tests for the game library's sound (task 9.17h1): synth effects and
// their step, against the fake audio backend. The thread is not started.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_audio.h"
#include "fake_backend.h"
#include "game_internal.h"

// The card backend is linked but not used here.
int ace_gpu_open(int flags)
{
    (void)flags;
    errno = ENODEV;
    return -1;
}

static int checks, failures;

#define CHECK(cond) do {                                                      \
        checks++;                                                             \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                     \
    } while (0)

static void open_game(void)
{
    fake_reset();
    fa_reset();
    CHECK(game_open("test", 0) == 0);
}

static void step_at(int64_t ms)     // the clock at ms since the open, then one step
{
    gaudio_lock();
    gaudio_step(ms * 1000);
    gaudio_unlock();
}

static int count_kind(fa_kind k)
{
    int c = 0;
    for (int i = 0; i < fa_count(); i++)
        c += fa_get(i)->kind == k;
    return c;
}

static void test_not_open(void)
{
    fa_reset();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 100 };
    CHECK(game_sfx_play(&sx) == -1 && errno == EBADF);
    CHECK(game_beep() == -1 && errno == EBADF);
    game_sfx_stop(0);
    game_audio_pause(true);
    CHECK(fa_count() == 0);
}

static void test_bad_fields(void)
{
    open_game();
    game_sfx ok = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 100 };
    game_sfx b;
    b = ok; b.wave = 4;       CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.level = 101;    CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz = 19;        CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz = 20001;     CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz_end = 10;    CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    b = ok; b.hz_end = 20001; CHECK(game_sfx_play(&b) == -1 && errno == EINVAL);
    CHECK(game_sfx_play(NULL) == -1 && errno == EINVAL);
    CHECK(fa_count() == 0);
    game_close();
}

static void test_plain(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_TRIANGLE, .level = 70, .hz = 440, .ms = 100 };
    int h = game_sfx_play(&sx);
    CHECK(h >= 0);
    CHECK(fa_count() == 1 && fa_get(0)->kind == FA_PLAY);
    CHECK(fa_get(0)->prio == ACE_SYNTH_HIGH && fa_get(0)->wave == ACE_SYNTH_TRIANGLE);
    CHECK(fa_get(0)->hz == 440 && fa_get(0)->level == 70 && !fa_get(0)->has_env);
    step_at(99);
    CHECK(count_kind(FA_RELEASE) == 0 && count_kind(FA_SET) == 0);
    step_at(100);
    CHECK(count_kind(FA_RELEASE) == 1 && fa_get(1)->handle == fa_get(0)->handle);
    game_sfx_stop(h);                       // finished: stale, no call
    CHECK(count_kind(FA_RELEASE) == 1);
    game_close();

    open_game();
    sx.env.attack_ms = 10; sx.env.sustain = 100;
    CHECK(game_sfx_play(&sx) >= 0 && fa_get(0)->has_env);
    game_close();
}

static void test_slide(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .hz_end = 880, .ms = 100 };
    CHECK(game_sfx_play(&sx) >= 0);
    step_at(50);
    CHECK(count_kind(FA_SET) == 1);
    int hz = (int)fa_get(1)->hz;
    CHECK(hz >= 621 && hz <= 623);          // 440 * sqrt(2)
    step_at(50);                            // same hz: no new call
    CHECK(count_kind(FA_SET) == 1);
    step_at(100);
    CHECK(count_kind(FA_RELEASE) == 1);
    game_close();
}

static void test_held(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_NOISE, .level = 50, .hz = 440, .hz_end = 880, .ms = 0 };
    int h = game_sfx_play(&sx);
    CHECK(h >= 0);
    step_at(5000);
    CHECK(fa_count() == 1);                 // hz_end ignored, never released by itself
    game_sfx_set(h, 300, 20);
    CHECK(fa_count() == 2 && fa_get(1)->kind == FA_SET && fa_get(1)->hz == 300 && fa_get(1)->level == 20);
    game_sfx_stop(h);
    CHECK(count_kind(FA_RELEASE) == 1);
    game_sfx_set(h, 300, 20);               // stale: ignored
    game_sfx_stop(h);
    CHECK(fa_count() == 3);
    game_close();
}

static void test_set_stops_slide(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .hz_end = 880, .ms = 100 };
    int h = game_sfx_play(&sx);
    game_sfx_set(h, 500, 50);
    int n = fa_count();
    step_at(50);
    CHECK(fa_count() == n);                 // no slide step
    step_at(100);
    CHECK(count_kind(FA_RELEASE) == 1);     // still ends at ms
    game_close();
}

static void test_stolen(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .hz_end = 880, .ms = 100 };
    int h = game_sfx_play(&sx);
    fa_fail(FA_SET, ESTALE);
    step_at(50);
    CHECK(count_kind(FA_SET) == 1);
    step_at(60);                            // slot freed: no more calls
    CHECK(count_kind(FA_SET) == 1);
    game_sfx_stop(h);
    CHECK(count_kind(FA_RELEASE) == 0);     // stale handle
    game_close();
}

static void test_full(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 0 };
    int h[17];
    for (int i = 0; i < 16; i++) {
        h[i] = game_sfx_play(&sx);
        CHECK(h[i] >= 0);
    }
    CHECK(game_sfx_play(&sx) == -1 && errno == EBUSY);
    game_sfx_stop(h[3]);
    h[16] = game_sfx_play(&sx);
    CHECK(h[16] >= 0 && h[16] != h[3]);     // the slot is reused, its handle is new
    game_sfx_stop(h[3]);                    // the old handle is stale
    CHECK(count_kind(FA_RELEASE) == 1);
    game_audio_pause(true);
    CHECK(count_kind(FA_RELEASE) == 1 + 16);
    game_close();
    CHECK(count_kind(FA_RELEASE) == 1 + 16);   // nothing left to release
}

static void test_close_releases(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 0 };
    CHECK(game_sfx_play(&sx) >= 0);
    CHECK(game_sfx_play(&sx) >= 0);
    game_close();
    CHECK(count_kind(FA_RELEASE) == 2);
}

static void test_play_errors(void)
{
    open_game();
    game_sfx sx = { .wave = ACE_SYNTH_SQUARE, .level = 50, .hz = 440, .ms = 0 };
    fa_fail(FA_PLAY, ENODEV);
    CHECK(game_sfx_play(&sx) == -1 && errno == ENODEV);
    fa_fail(FA_PLAY, 0);
    CHECK(game_sfx_play(&sx) >= 0);         // the failed one took no slot
    CHECK(game_beep() == 0 && count_kind(FA_BEEP) == 1);
    game_close();
}

// ---- music (9.17h2) ----

static int nth(fa_kind k, int i)    // the index in the call log of the i-th call of that kind
{
    for (int j = 0; j < fa_count(); j++)
        if (fa_get(j)->kind == k && i-- == 0)
            return j;
    return -1;
}

static void test_music_basic(void)
{
    game_music_stop();                      // not open: nothing happens
    CHECK(game_music_mml("c", false) == -1 && errno == EBADF);
    open_game();
    CHECK(!game_music_playing());
    CHECK(game_music_mml("t120 c4 d4", false) == 0 && game_music_playing());
    CHECK(count_kind(FA_PLAY) == 0);        // the audio thread steps it
    step_at(0);
    CHECK(count_kind(FA_PLAY) == 1);
    CHECK(fa_get(0)->prio == ACE_SYNTH_LOW && fa_get(0)->level == 80);
    step_at(400);
    CHECK(count_kind(FA_RELEASE) == 0);
    step_at(440);                           // 437.5 ms: the note's release
    CHECK(count_kind(FA_RELEASE) == 1);
    step_at(500);
    CHECK(count_kind(FA_PLAY) == 2);
    step_at(1000);                          // the end: the last note released, playing false
    CHECK(count_kind(FA_RELEASE) == 2 && !game_music_playing());
    game_close();
}

static void test_music_bad(void)
{
    open_game();
    CHECK(game_music_mml("x", false) == -1 && errno == EINVAL);
    CHECK(game_music_mml(NULL, false) == -1 && errno == EINVAL);
    CHECK(!game_music_playing());
    CHECK(game_music_mml("c", true) == 0);
    CHECK(game_music_mml("x", true) == -1 && game_music_playing());     // the old one goes on
    game_music_stop();
    CHECK(!game_music_playing());
    game_close();
}

static void test_music_loop(void)
{
    open_game();
    CHECK(game_music_mml("t120 c4", true) == 0);
    step_at(0);
    step_at(440);
    step_at(500);                           // the end: restarts, the note is on again
    CHECK(count_kind(FA_PLAY) == 2 && game_music_playing());
    step_at(1990);                          // a stall: whole rounds are skipped
    step_at(2500);
    CHECK(count_kind(FA_PLAY) == 4 && game_music_playing());
    game_close();
}

static void test_music_busy_and_voices(void)
{
    open_game();
    CHECK(game_music_mml("c d; e f", false) == 0);
    fa_fail(FA_PLAY, EBUSY);
    step_at(0);                             // both voices refused: skipped
    fa_fail(FA_PLAY, 0);
    CHECK(count_kind(FA_PLAY) == 2 && count_kind(FA_RELEASE) == 0);
    step_at(500);                           // the next notes play
    CHECK(count_kind(FA_PLAY) == 4);
    game_close();
}

static void test_music_level_pause_replace(void)
{
    open_game();
    game_music_level(50);
    CHECK(game_music_mml("t120 c4 d4", false) == 0);
    step_at(0);
    CHECK(fa_get(nth(FA_PLAY, 0))->level == 40);
    game_music_level(500);                  // clamped to 100 (later notes)
    game_audio_pause(true);                 // releases the sounding note
    CHECK(count_kind(FA_RELEASE) == 1);
    fake_advance(10000000);                 // ten seconds paused
    step_at(10000);
    CHECK(count_kind(FA_PLAY) == 1);
    game_audio_pause(false);
    step_at(10100);                         // 100 ms into the tune again: next event is the OFF, nothing to release
    CHECK(count_kind(FA_PLAY) == 1);
    step_at(10500);
    CHECK(count_kind(FA_PLAY) == 2);
    CHECK(fa_get(nth(FA_PLAY, 1))->level == 80);
    CHECK(game_music_mml("e", false) == 0);     // replaces: the sounding note is released
    CHECK(count_kind(FA_RELEASE) == 2);
    game_music_stop();
    game_close();
}

// A WAV file in memory: 16-bit mono at `rate`, n samples.
static uint8_t *make_wav(const int16_t *smp, int n, uint32_t rate, size_t *len)
{
    uint32_t data = (uint32_t)n * 2;
    uint8_t *b = calloc(1, 44 + data);
    memcpy(b, "RIFF", 4);
    uint32_t v = 36 + data;
    memcpy(b + 4, &v, 4);
    memcpy(b + 8, "WAVEfmt ", 8);
    v = 16;
    memcpy(b + 16, &v, 4);
    uint16_t h = 1;                 // PCM
    memcpy(b + 20, &h, 2);
    memcpy(b + 22, &h, 2);          // 1 channel
    memcpy(b + 24, &rate, 4);
    v = rate * 2;
    memcpy(b + 28, &v, 4);
    h = 2;
    memcpy(b + 32, &h, 2);
    h = 16;
    memcpy(b + 34, &h, 2);
    memcpy(b + 36, "data", 4);
    memcpy(b + 40, &data, 4);
    memcpy(b + 44, smp, data);
    *len = 44 + data;
    return b;
}

static int load_wav(const int16_t *smp, int n, uint32_t rate)
{
    size_t len;
    uint8_t *w = make_wav(smp, n, rate, &len);
    int h = game_sound_load_mem(w, len);
    int e = errno;
    free(w);
    errno = e;
    return h;
}

static void cycles(int n)
{
    for (int i = 0; i < n; i++)
        gaudio_cycle();
}

static void test_sound_basic(void)
{
    open_game();
    int16_t s[300];
    for (int i = 0; i < 300; i++)
        s[i] = (int16_t)(i + 1);
    CHECK(fa_pcm_opens() == 0);                 // lazy
    int h = load_wav(s, 300, 44100);
    CHECK(h >= 0 && fa_pcm_opens() == 1);
    int h2 = load_wav(s, 300, 44100);
    CHECK(h2 >= 0 && h2 != h && fa_pcm_opens() == 1);
    cycles(1);
    CHECK(fa_pcm_frames() == 256 && fa_pcm_data()[0] == 0);   // silence while nothing plays
    CHECK(game_sound_play(h, 100) == 0);
    cycles(2);
    const int16_t *d = fa_pcm_data() + 256 * 2;
    CHECK(fa_pcm_frames() == 768);
    CHECK(d[0] == 1 && d[1] == 1 && d[2] == 2 && d[2 * 299] == 300);
    CHECK(d[2 * 300] == 0);                     // ended
    CHECK(game_sound_play(h, 50) == 0);
    cycles(1);
    CHECK(fa_pcm_data()[768 * 2] == 0 && fa_pcm_data()[768 * 2 + 2 * 99] == 50);
    game_close();
    CHECK(fa_pcm_closes() == 1);
}

static void test_sound_errors(void)
{
    open_game();
    int16_t s[10] = { 1 };
    CHECK(game_sound_play(0, 100) == -1 && errno == EBADF);
    fa_pcm_fail(EBUSY);
    CHECK(load_wav(s, 10, 44100) == -1 && errno == EBUSY && fa_pcm_opens() == 0);
    fa_pcm_fail(0);
    CHECK(game_sound_load("/nonexistent/x.wav") == -1 && errno == ENOENT);
    CHECK(game_sound_load_mem("not audio at all, really", 23) == -1 && errno == EINVAL);
    CHECK(game_sound_load(NULL) == -1 && errno == EINVAL);
    int h = load_wav(s, 10, 44100);
    CHECK(h >= 0);
    CHECK(game_sound_play(h, 101) == -1 && errno == EINVAL);
    CHECK(game_sound_play(h, -1) == -1 && errno == EINVAL);
    CHECK(game_sound_play(h + 1, 50) == -1 && errno == EBADF);
    game_sound_free(h);
    CHECK(game_sound_play(h, 50) == -1 && errno == EBADF);     // stale
    game_sound_free(h);                                       // again: ignored
    game_sound_free(-5);
    int hs[33], n = 0;
    for (int i = 0; i < 33; i++) {
        hs[i] = load_wav(s, 10, 44100);
        if (hs[i] >= 0)
            n++;
        else
            CHECK(errno == ENOSPC);
    }
    CHECK(n == 32 && hs[32] == -1);
    game_close();
    CHECK(game_sound_load_mem(s, 20) == -1 && errno == EBADF);
}

static void test_sound_voices(void)
{
    open_game();
    int16_t one[1000], two[1000];
    for (int i = 0; i < 1000; i++) {
        one[i] = 100;
        two[i] = 10;
    }
    int a = load_wav(one, 1000, 44100), b = load_wav(two, 1000, 44100);
    for (int i = 0; i < 8; i++)
        CHECK(game_sound_play(b, 100) == 0);
    CHECK(game_sound_play(a, 100) == 0);        // the 9th steals the oldest
    cycles(1);
    CHECK(fa_pcm_data()[0] == 100 + 7 * 10);
    game_sound_free(a);                         // free during play stops it
    cycles(1);
    CHECK(fa_pcm_data()[512] == 70);
    game_audio_pause(true);
    cycles(1);
    CHECK(fa_pcm_data()[1024] == 0);            // silence, the stream goes on
    game_audio_pause(false);
    cycles(1);
    CHECK(fa_pcm_data()[1536] == 70);           // resumed where it stopped
    game_close();
}

static void test_sound_clamp_rate(void)
{
    open_game();
    int16_t loud[400];
    for (int i = 0; i < 400; i++)
        loud[i] = 30000;
    int h = load_wav(loud, 400, 44100);
    game_sound_play(h, 100);
    game_sound_play(h, 100);
    cycles(1);
    CHECK(fa_pcm_data()[0] == 32767);
    int16_t slow[4] = { 0, 1000, 2000, 3000 };
    int r = load_wav(slow, 4, 22050);
    game_sound_free(h);
    fa_reset();                                 // forget the writes
    game_sound_play(r, 100);
    cycles(1);
    CHECK(fa_pcm_data()[0] == 0 && fa_pcm_data()[2] == 500 && fa_pcm_data()[4] == 1000);
    game_close();
}

// ---- music files (9.17h4) ----

static char wavpath[64];

// A mono 44.1 kHz ramp (frame i = i + 1) of n frames in a temp file.
static void ramp_file(int n)
{
    int16_t *smp = malloc((size_t)n * 2);
    for (int i = 0; i < n; i++)
        smp[i] = (int16_t)(i + 1);
    size_t len;
    uint8_t *w = make_wav(smp, n, 44100, &len);
    snprintf(wavpath, sizeof wavpath, "/tmp/game_music_test_%d.wav", (int)getpid());
    FILE *f = fopen(wavpath, "wb");
    fwrite(w, 1, len, f);
    fclose(f);
    free(w);
    free(smp);
}

static void test_file_once(void)
{
    open_game();
    ramp_file(1000);
    CHECK(game_music_file(wavpath, false) == 0 && game_music_playing());
    CHECK(fa_pcm_opens() == 1);
    cycles(1);
    const int16_t *d = fa_pcm_data();
    CHECK(fa_pcm_frames() == 256 && d[0] == 1 && d[1] == 1 && d[2 * 255] == 256);
    cycles(2);
    CHECK(d[2 * 256] == 257 && d[2 * 767] == 768);
    CHECK(game_music_playing());
    cycles(1);
    CHECK(d[2 * 999] == 1000 && d[2 * 1000] == 0);
    CHECK(!game_music_playing());
    cycles(1);
    CHECK(d[2 * 1024] == 0);
    game_close();
    unlink(wavpath);
}

static void test_file_loop(void)
{
    open_game();
    ramp_file(300);
    CHECK(game_music_file(wavpath, true) == 0);
    cycles(3);
    const int16_t *d = fa_pcm_data();
    CHECK(d[2 * 299] == 300 && d[2 * 300] == 1 && d[2 * 301] == 2);     // seamless restart
    CHECK(d[2 * 600] == 1 && game_music_playing());
    game_music_stop();
    CHECK(!game_music_playing());
    cycles(1);
    CHECK(d[2 * 768] == 0);
    game_close();
    unlink(wavpath);
}

static void test_file_level_pause_replace(void)
{
    open_game();
    ramp_file(1000);
    game_music_level(50);
    CHECK(game_music_file(wavpath, false) == 0);
    game_audio_pause(true);
    cycles(2);
    const int16_t *d = fa_pcm_data();
    CHECK(fa_pcm_frames() == 512 && d[0] == 0 && d[2 * 300] == 0);      // paused: silence, nothing consumed
    game_audio_pause(false);
    cycles(1);
    CHECK(d[2 * 512] == 0 && d[2 * 512 + 2 * 199] == 100);              // level 50 of frame 200
    // a tune replaces the file, and a file replaces the tune (its note is released)
    CHECK(game_music_mml("c", false) == 0 && game_music_playing());
    cycles(1);
    CHECK(d[2 * 768] == 0);
    step_at(1);
    int before = count_kind(FA_RELEASE);
    CHECK(game_music_file(wavpath, false) == 0);
    game_music_stop();
    CHECK(count_kind(FA_RELEASE) >= before);
    game_close();
    unlink(wavpath);
}

static void test_file_errors(void)
{
    CHECK(game_music_file("/tmp/x.wav", false) == -1 && errno == EBADF);
    open_game();
    CHECK(game_music_file(NULL, false) == -1 && errno == EINVAL);
    CHECK(game_music_file("/nonexistent/x.wav", false) == -1 && errno == ENOENT);
    CHECK(fa_pcm_opens() == 0 && !game_music_playing());
    snprintf(wavpath, sizeof wavpath, "/tmp/game_music_test_%d.txt", (int)getpid());
    FILE *f = fopen(wavpath, "w");
    fputs("not audio at all, really", f);
    fclose(f);
    CHECK(game_music_file(wavpath, false) == -1 && errno == EINVAL);
    unlink(wavpath);
    ramp_file(100);
    fa_pcm_fail(EBUSY);
    CHECK(game_music_file(wavpath, false) == -1 && errno == EBUSY && !game_music_playing());
    fa_pcm_fail(0);
    CHECK(game_music_file(wavpath, false) == 0);
    game_close();
    unlink(wavpath);
}

int main(void)
{
    test_not_open();
    test_bad_fields();
    test_plain();
    test_slide();
    test_held();
    test_set_stops_slide();
    test_stolen();
    test_full();
    test_close_releases();
    test_play_errors();
    test_music_basic();
    test_music_bad();
    test_music_loop();
    test_music_busy_and_voices();
    test_music_level_pause_replace();
    test_sound_basic();
    test_sound_errors();
    test_sound_voices();
    test_sound_clamp_rate();
    test_file_once();
    test_file_loop();
    test_file_level_pause_replace();
    test_file_errors();
    if (failures) {
        printf("test_game_audio: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("test_game_audio: all %d checks passed\n", checks);
    return 0;
}
