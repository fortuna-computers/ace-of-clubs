// Host tests of the games' shared code (task 9.4e1): pixmap, scores and the
// sound mute, with the game library's calls replaced by stubs below.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../pixmap.h"
#include "../scores.h"
#include "../sound.h"

// ---- stubs of the game library
static int sfx_played, pause_calls, last_pause, tunes, tune_loop;
static size_t uploaded_n;
static uint8_t uploaded[64];
static bool sfx_fails;

int game_sfx_play(const game_sfx *s)
{
    (void)s;
    if (sfx_fails) {
        errno = EBUSY;
        return -1;
    }
    sfx_played++;
    return 0;
}
void game_audio_pause(bool on) { pause_calls++; last_pause = on; }
int game_music_mml(const char *mml, bool loop) { (void)mml; tunes++; tune_loop = loop; return 0; }
void game_music_stop(void) {}
int game_image_upload(const void *fvb, size_t n)
{
    uploaded_n = n;
    memcpy(uploaded, fvb, n < sizeof uploaded ? n : sizeof uploaded);
    return 7;
}

// ---- pixmap
static void test_pixmap(void)
{
    size_t n = 0;
    const char *two[] = { "0f", "a." };
    uint8_t *p = pixmap_fvb(two, 2, &n);
    assert(p && n == 9 + 2);
    assert(p[0] == 'F' && p[1] == 'B' && p[2] == 1);
    assert(p[3] == 2 && p[4] == 0 && p[5] == 2 && p[6] == 0);
    assert(p[7] == 1);                  // first unused color
    assert(p[8] == 0);                  // format 0
    assert(p[9] == 0x0F);
    assert(p[10] == 0xA1);              // 'a', then '.' as the transparent index
    free(p);

    const char *odd[] = { "123", "4.6" };
    p = pixmap_fvb(odd, 2, &n);
    assert(p && n == 9 + 2 * 2);        // rows padded to whole bytes
    assert(p[7] == 0);
    assert(p[9] == 0x12 && p[10] == 0x30);
    assert(p[11] == 0x40 && p[12] == 0x60);
    free(p);

    const char *solid[] = { "01" };
    p = pixmap_fvb(solid, 1, &n);
    assert(p && p[7] == 255);           // no '.': nothing is transparent
    free(p);

    const char *all[] = { "0123456789abcdef.", };
    assert(pixmap_fvb(all, 1, &n) == NULL && errno == EINVAL);
    const char *all_ok[] = { "0123456789abcde." };
    p = pixmap_fvb(all_ok, 1, &n);
    assert(p && p[7] == 15);
    free(p);

    const char *ragged[] = { "00", "0" };
    assert(pixmap_fvb(ragged, 2, &n) == NULL && errno == EINVAL);
    const char *bad[] = { "0g" };
    assert(pixmap_fvb(bad, 1, &n) == NULL && errno == EINVAL);
    const char *empty[] = { "" };
    assert(pixmap_fvb(empty, 1, &n) == NULL && errno == EINVAL);
    assert(pixmap_fvb(two, 0, &n) == NULL && errno == EINVAL);

    assert(pixmap_load(two, 2) == 7 && uploaded_n == 11 && uploaded[9] == 0x0F);
    assert(pixmap_load(bad, 1) == -1 && errno == EINVAL);
}

// ---- scores
static void test_scores(void)
{
    char dir[] = "/tmp/scoresXXXXXX";
    assert(mkdtemp(dir));
    setenv("HOME", dir, 1);
    assert(scores_get("snake") == 0);   // no file
    assert(scores_put("snake", 10, false) == 1);
    assert(scores_get("snake") == 10);
    assert(scores_put("snake", 7, false) == 0 && scores_get("snake") == 10);
    assert(scores_put("snake", 10, false) == 0);    // a tie is not a new best
    assert(scores_put("snake", 12, false) == 1 && scores_get("snake") == 12);

    assert(scores_put("solitaire", 300, true) == 1);    // first line always wins
    assert(scores_put("solitaire", 400, true) == 0 && scores_get("solitaire") == 300);
    assert(scores_put("solitaire", 250, true) == 1 && scores_get("solitaire") == 250);
    assert(scores_get("snake") == 12);                  // the other line is kept

    char path[256];
    snprintf(path, sizeof path, "%s/.scores", dir);
    FILE *f = fopen(path, "a");     // an unknown line stays through a rewrite
    fputs("future thing\n", f);
    fclose(f);
    assert(scores_put("snake", 20, false) == 1);
    f = fopen(path, "r");
    char all[256] = "";
    fread(all, 1, sizeof all - 1, f);
    fclose(f);
    assert(strstr(all, "future thing\n") && strstr(all, "snake 20\n") && strstr(all, "solitaire 250\n"));

    chmod(dir, 0500);               // unwritable: -1, errno, the old value stays
    if (geteuid() != 0) {
        assert(scores_put("snake", 30, false) == -1 && errno == EACCES);
        assert(scores_get("snake") == 20);
    }
    chmod(dir, 0700);
    remove(path);
    rmdir(dir);
}

// ---- sound
static void test_sound(void)
{
    game_sfx s = { .wave = 0, .level = 50, .hz = 440, .ms = 10 };
    snd_sfx(&s);
    assert(sfx_played == 1 && !snd_muted());
    snd_toggle_mute();
    assert(snd_muted() && last_pause == 1);
    snd_sfx(&s);
    assert(sfx_played == 1);            // muted: skipped
    snd_pause(true);
    snd_pause(false);
    assert(last_pause == 1);            // still muted after a pause ends
    snd_toggle_mute();
    assert(!snd_muted() && last_pause == 0);
    snd_pause(true);
    assert(last_pause == 1);
    snd_sfx(&s);
    assert(sfx_played == 1);            // paused: skipped
    snd_pause(false);
    assert(last_pause == 0);
    sfx_fails = true;
    snd_sfx(&s);                        // an error is logged once, never fatal
    snd_sfx(&s);
    snd_tune("c");
    assert(tunes == 1 && tune_loop == 1);
    snd_tune_once("c");
    assert(tunes == 2 && tune_loop == 0);
}

int main(void)
{
    test_pixmap();
    test_scores();
    test_sound();
    puts("test_common: ok");
    return 0;
}
