// gametest: checks the game library (sdk/game, task 9.17a) against the real
// window manager: what the host tests (sdk/game/test/) can't, since they use
// a fake backend. Needs the graphics card, and no WM running: it starts
// /sys/wm/wm itself, with its log in gametest.log, and kills it at the end.
// Prints one line per failed check, the fps the window reached, and a summary.
#include <errno.h>
#include <fcntl.h>
#include <game.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wm_client.h>

extern char **environ;

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

#define LOG "gametest.log"

static int wm_pid;

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static int spawn(const char *path, char *const argv[], int out)
{
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (out >= 0) {
        posix_spawn_file_actions_adddup2(&fa, out, 1);
        posix_spawn_file_actions_adddup2(&fa, out, 2);
    }
    int pid;
    int err = posix_spawn(&pid, path, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    return err == 0 ? pid : -1;
}

static bool file_has(const char *path, const char *text)
{
    static char buf[16384];
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    buf[n > 0 ? n : 0] = '\0';
    return strstr(buf, text) != NULL;
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static wm_client_info clients[16];
static wm_window_info windows[64];
static int nclients, nwindows;

static bool list(void)
{
    return wm_sync() == 0 && wm_list(clients, 16, &nclients, windows, 64, &nwindows) == 0;
}

static wm_client_info *me(void)
{
    for (int i = 0; i < nclients && i < 16; i++) {
        if (clients[i].self)
            return &clients[i];
    }
    return NULL;
}

static wm_window_info *my_window(void)
{
    for (int i = 0; i < nwindows && i < 64; i++) {
        if (windows[i].owner == getpid())
            return &windows[i];
    }
    return NULL;
}

// Read the events waiting for up to ms: whether any was an error (a
// refused message). The game loop isn't running, so nothing else reads them.
static bool any_error(int ms)
{
    bool err = false;
    wm_event ev;
    long end = now_ms() + ms;
    while (now_ms() < end) {
        int r = wm_event_next(&ev, 20);
        if (r < 0)
            return true;
        if (r == 1 && ev.type == WM_EV_ERROR) {
            fprintf(stderr, "gametest: error event: msg 0x%02x errno %d\n", ev.error.msg_type,
                    ev.error.err);
            err = true;
        }
    }
    return err;
}

// A 16x16 FVB, uncompressed, transparent 0, a checker of colors 2 and 5.
static uint8_t fvb[9 + 8 * 16] = { 'F', 'B', 1, 16, 0, 16, 0, 0, 0 };

static void test_start(void)
{
    errno = 0;
    CHECK(game_open("gametest", 0) == -1 && errno == ENOENT);   // no WM yet
    int log = open(LOG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    CHECK(log >= 0);
    char *argv[] = { "wm", NULL };
    wm_pid = spawn("/sys/wm/wm", argv, log);
    close(log);
    CHECK(wm_pid > 0);
    long end = now_ms() + 5000;
    while (!file_has(LOG, "wm: running") && now_ms() < end)
        usleep(50000);
    CHECK(file_has(LOG, "wm: running"));
}

static void test_open(void)
{
    CHECK(game_open("gametest", 0) == 0);
    errno = 0;
    CHECK(game_open("again", 0) == -1 && errno == EISCONN);
    CHECK(list());
    wm_window_info *w = my_window();
    CHECK(w != NULL);
    if (w) {
        CHECK(w->r.w == GAME_W && w->r.h == GAME_H);
        CHECK(w->fixed && w->motion && !w->popup);
        CHECK(strcmp(w->title, "gametest (Ctrl+Enter for full screen)") == 0);
    }
}

static void test_draw(void)
{
    for (int i = 9; i < (int)sizeof fvb; i++)
        fvb[i] = (i / 8) % 2 ? 0x25 : 0x52;
    int img = game_image_upload(fvb, sizeof fvb);
    CHECK(img > 0);
    int w = 0, h = 0;
    CHECK(game_image_size(img, &w, &h) == 0 && w == 16 && h == 16);

    game_clear(1);
    game_pixel(5, 5, 15);
    game_line(0, 0, 319, 239, 14);
    game_rect(10, 10, 50, 30, 4, true);
    game_rect(10, 50, 50, 30, 4, false);
    game_circle(160, 120, 30, 10, true);
    game_circle(160, 120, 40, 11, false);
    int xy[] = { 200, 10, 260, 10, 230, 60 };
    game_poly(xy, 3, 13, true);
    game_poly(xy, 3, 15, false);
    game_text(4, 220, 0, 15, GAME_TRANSPARENT, "gametest");
    game_text(4, 200, 4, 0, 15, "tiny");
    game_image(100, 100, img);
    game_image_ex(120, 100, img, 4, 4, 8, 8, GAME_FLIP_H | GAME_ROT_90);
    CHECK(game_flush() == 0);
    CHECK(!any_error(300));

    CHECK(game_scroll(0, 1, 0) == 0);
    CHECK(game_flush() == 0);
    CHECK(!any_error(300));

    // Slots: two more, one freed.
    int b = game_image_upload(fvb, sizeof fvb);
    CHECK(b > 0 && b != img);
    CHECK(list() && me() && me()->images == 2);
    game_image_free(b);
    CHECK(list() && me() && me()->images == 1);
    errno = 0;
    CHECK(game_image_size(b, &w, &h) == -1 && errno == EBADF);
    errno = 0;
    CHECK(game_image_load("/sd/no-such.fvb") == -1 && errno == ENOENT);
    fvb[0] = 'X';
    errno = 0;
    CHECK(game_image_upload(fvb, sizeof fvb) == -1 && errno == EINVAL);
    fvb[0] = 'F';
    CHECK(list() && me() && me()->images == 1);
}

typedef struct {
    int updates, draws;
    long start;
    long run_ms;
} run_state;

static void on_update(void *user)
{
    run_state *s = user;
    s->updates++;
    if (now_ms() - s->start >= s->run_ms)
        game_quit();
}

static void on_draw(void *user)
{
    run_state *s = user;
    s->draws++;
    game_clear(0);
    game_rect(s->updates % (GAME_W - 20), 100, 20, 20, 12, true);
}

static void test_run(void)
{
    run_state s = { .run_ms = 2000 };
    game_callbacks cb = { on_update, on_draw, NULL };
    game_set_fps(60);
    s.start = now_ms();
    CHECK(game_run(&cb, &s) == 0);
    long took = now_ms() - s.start;
    int fps = game_fps();
    printf("gametest: %d updates, %d frames in %ld ms; game_fps %d\n", s.updates, s.draws, took, fps);
    CHECK(fps > 0);
    CHECK(s.updates >= 110 && s.updates <= 130);
    CHECK(took < 2500);
    CHECK(game_ticks() >= 2000);
    CHECK(fps >= 50);   // double-buffered and paced on the card's frame events (9.17f2)
}

// Minimized (the WM drops the DRAW, so no frame events): the loop's update
// steps keep their rate on the 100 ms fallback, with no error.
static uint16_t min_win;

static void on_update_min(void *user)
{
    run_state *s = user;
    if (s->updates == 0)
        wm_window_state(min_win, WM_STATE_MINIMIZED);
    on_update(user);
}

static void test_minimized(void)
{
    CHECK(list() && my_window() != NULL);
    min_win = (uint16_t)my_window()->id;
    run_state s = { .run_ms = 1000 };
    game_callbacks cb = { on_update_min, on_draw, NULL };
    s.start = now_ms();
    CHECK(game_run(&cb, &s) == 0);
    printf("gametest: minimized: %d updates, %d frames\n", s.updates, s.draws);
    CHECK(s.updates >= 50 && s.updates <= 70);
    CHECK(s.draws >= 1);
    CHECK(wm_window_state(min_win, WM_STATE_NORMAL) == 0);
    CHECK(!any_error(300));
}

// The switch at run time (9.17e2): window -> full screen -> window, an image
// kept across both, the window back in the WM's list, no refused message.
static void test_switch(void)
{
    int img = game_image_upload(fvb, sizeof fvb);
    CHECK(img > 0);
    CHECK(game_fullscreen(true) == 0 && game_is_fullscreen());
    CHECK(game_fullscreen(true) == 0);
    game_clear(0);
    game_image(10, 10, img);
    CHECK(game_flush() == 0);
    CHECK(game_fullscreen(false) == 0 && !game_is_fullscreen());
    // The WM recreates the window and sends LOST: a short run takes it
    // (images uploaded again), then the same handle draws.
    run_state s = { .start = now_ms(), .run_ms = 400 };
    game_callbacks cb = { on_update, on_draw, NULL };
    CHECK(game_run(&cb, &s) == 0);
    CHECK(list() && my_window() != NULL);
    int w = 0, h = 0;
    CHECK(game_image_size(img, &w, &h) == 0 && w == 16);
    game_image(10, 10, img);
    CHECK(game_flush() == 0);
    CHECK(!any_error(300));
    game_image_free(img);
}

// Full screen under the WM: the card lent, 60 fps paced on "frame shown",
// the card back at game_close (a connection of ours is answered again).
static void test_fullscreen(void)
{
    game_close();                           // the window of test_open
    CHECK(game_open("gametest fs", GAME_FULLSCREEN) == 0);
    CHECK(game_is_fullscreen());
    int img = game_image_upload(fvb, sizeof fvb);
    CHECK(img > 0);
    game_image(10, 10, img);
    CHECK(game_flush() == 0);

    run_state s = { .run_ms = 2000 };
    game_callbacks cb = { on_update, on_draw, NULL };
    game_set_fps(60);
    s.start = now_ms();
    CHECK(game_run(&cb, &s) == 0);
    int fps = game_fps();
    printf("gametest: full screen: %d updates, %d frames in %ld ms; game_fps %d\n",
           s.updates, s.draws, now_ms() - s.start, fps);
    CHECK(fps >= 55);
    CHECK(s.updates >= 110 && s.updates <= 130);

    game_close();
    CHECK(!game_is_fullscreen());
    CHECK(wm_connect() == 0);
    CHECK(list());                          // the WM answers: it has the card back
    wm_disconnect();
    usleep(300000);                         // let the WM finish recovering
}

// With no WM: the card is opened directly, runs 1 s, and goes back to
// terminal mode at game_close (game.t checks sh answers after).
static int run_nowm(void)
{
    CHECK(game_open("gametest", GAME_FULLSCREEN) == 0);
    CHECK(game_is_fullscreen());
    run_state s = { .start = now_ms(), .run_ms = 1000 };
    game_callbacks cb = { on_update, on_draw, NULL };
    CHECK(game_run(&cb, &s) == 0);
    CHECK(game_fps() >= 55 || s.updates < 100);
    game_close();
    CHECK(!game_is_fullscreen());
    CHECK(game_open("gametest", GAME_FULLSCREEN) == 0);
    errno = 0;
    CHECK(game_fullscreen(false) == -1 && errno == ENOENT);   // no WM to go back to
    CHECK(game_is_fullscreen());
    game_close();
    printf("gametest nowm: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}

// Sound (task 9.17h1): the calls against the real synthesizer. With no audio
// (ENODEV) they are skipped, as a game would carry on silent.
static void test_sound(void)
{
    game_sfx bad = { .wave = 9, .level = 50, .hz = 440, .ms = 100 };
    CHECK(game_sfx_play(&bad) == -1 && errno == EINVAL);
    game_sfx slide = { .wave = ACE_SYNTH_SQUARE, .level = 20, .hz = 440,
                       .hz_end = 880, .ms = 200 };
    int h = game_sfx_play(&slide);
    if (h < 0 && errno == ENODEV) {
        printf("gametest: sound skipped: no audio\n");
        return;
    }
    CHECK(h >= 0);
    CHECK(game_beep() == 0);
    usleep(300000);                 // the slide ends by itself
    game_sfx_stop(h);               // a stale handle: ignored

    game_sfx held = { .wave = ACE_SYNTH_NOISE, .level = 0, .hz = 300 };
    int hs[17], got = 0;
    for (int i = 0; i < 17; i++) {
        hs[i] = game_sfx_play(&held);
        if (hs[i] >= 0)
            got++;
        else
            CHECK(errno == EBUSY);
    }
    printf("gametest: %d of 17 held sfx started\n", got);
    CHECK(got >= 16);
    game_audio_pause(true);
    game_sfx_set(hs[0], 500, 0);    // stale after the pause: ignored
    for (int i = 0; i < 17; i++)
        game_sfx_stop(hs[i]);

    CHECK(game_music_mml("x", false) == -1 && errno == EINVAL);
    CHECK(!game_music_playing());
    CHECK(game_music_mml("t200 c8 e8 g8", false) == 0 && game_music_playing());
    usleep(100000);
    game_audio_pause(true);
    game_audio_pause(false);
    CHECK(game_music_playing());
    game_music_level(30);
    usleep(100000);
    game_music_stop();
    CHECK(!game_music_playing());
    CHECK(game_music_mml("c", true) == 0);
    usleep(1000);
    game_music_stop();

    // Samples (9.17h3): a 0.1 s mono 8 kHz WAV built here, loaded from a file.
    unsigned char wav[44 + 1600];
    unsigned data = 1600, rate = 8000;
    memset(wav, 0, sizeof wav);
    memcpy(wav, "RIFF", 4);
    wav[4] = (36 + data) & 255; wav[5] = (36 + data) >> 8;
    memcpy(wav + 8, "WAVEfmt ", 8);
    wav[16] = 16; wav[20] = 1; wav[22] = 1;
    wav[24] = rate & 255; wav[25] = rate >> 8;
    wav[28] = (rate * 2) & 255; wav[29] = (rate * 2) >> 8;
    wav[32] = 2; wav[34] = 16;
    memcpy(wav + 36, "data", 4);
    wav[40] = data & 255; wav[41] = data >> 8;
    for (int i = 0; i < 800; i++) {
        int v = (i / 10 % 2) ? 6000 : -6000;
        wav[44 + 2 * i] = v & 255;
        wav[45 + 2 * i] = (v >> 8) & 255;
    }
    const char *path = "/sd/tmp/gametest.wav";      // /tmp is not writable on the board
    FILE *f = fopen(path, "wb");
    if (!f) {
        printf("gametest: sample test skipped: cannot write %s\n", path);
        return;
    }
    fwrite(wav, 1, sizeof wav, f);
    fclose(f);
    errno = 0;
    CHECK(game_sound_load("/sd/tmp/gametest-missing.wav") == -1 && errno == ENOENT);
    int snd = game_sound_load(path);
    if (snd < 0 && errno == EBUSY) {
        printf("gametest: sample test skipped: no PCM stream free\n");
    } else {
        CHECK(snd >= 0);
        CHECK(game_sound_play(snd, 50) == 0);
        usleep(150000);
        CHECK(game_sound_play(snd + 1000, 50) == -1 && errno == EBADF);
        game_sound_free(snd);
        CHECK(game_sound_play(snd, 50) == -1 && errno == EBADF);
        int m = game_sound_load_mem(wav, sizeof wav);
        CHECK(m >= 0);
        game_sound_free(m);

        // Music files (9.17h4): the same WAV as the music, not looping: 0.1 s long.
        errno = 0;
        CHECK(game_music_file("/sd/tmp/gametest-missing.wav", false) == -1 && errno == ENOENT);
        CHECK(game_music_file(path, false) == 0);
        CHECK(game_music_playing());
        usleep(300000);
        CHECK(!game_music_playing());
        CHECK(game_music_file(path, true) == 0);
        usleep(300000);
        CHECK(game_music_playing());            // looping
        game_music_stop();
        CHECK(!game_music_playing());
        // A MOD as the music (one MOD per process): a second MOD replaces it, and a
        // sample load of a MOD meanwhile is EBUSY.
        const char *mod = "/sys/tests/tone.mod";
        if (game_music_file(mod, true) == 0) {
            CHECK(game_music_playing());
            errno = 0;
            CHECK(game_sound_load(mod) == -1 && errno == EBUSY);
            CHECK(game_music_file(mod, true) == 0);
            game_music_stop();
        } else {
            printf("gametest: MOD music skipped: %s\n", strerror(errno));
        }
    }
    remove(path);
}

static void test_close(void)
{
    game_close();
    CHECK(game_open("gametest 2", 0) == 0);   // a fresh connection: nothing left
    CHECK(list() && me() && me()->images == 0 && me()->windows == 1);
    game_close();
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "nowm") == 0) {
        if (exists("/mq/wm")) {
            fprintf(stderr, "gametest: a window manager is running already; stop it first\n");
            return 1;
        }
        return run_nowm();
    }
    if (argc != 1) {
        fprintf(stderr, "usage: gametest [nowm]\n");
        return 2;
    }
    if (exists("/mq/wm")) {
        fprintf(stderr, "gametest: a window manager is running already; stop it first\n");
        return 1;
    }
    test_start();
    test_open();
    test_draw();
    test_sound();
    test_run();
    test_minimized();
    test_switch();
    test_fullscreen();
    test_close();
    CHECK(!file_has(LOG, "out of sync"));   // no card errors all along
    if (wm_pid > 0) {
        kill(wm_pid, SIGTERM);
        waitpid(wm_pid, NULL, 0);
    }
    if (failed == 0)
        unlink(LOG);   // kept when something failed
    printf("gametest: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
