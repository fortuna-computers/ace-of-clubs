// play: play WAV, MP3 and MOD files (task 11.10b; sdk/audiofile and ace_pcm_open).
//
//   play [-q] file...
//
// Keys on a terminal: space pause, left/right seek 5 s, n next file, q quit.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include <ace/audio.h>

#include "play_core.h"

#define CHUNK_FRAMES    1024
#define RING_FRAMES     8192    // the kernel's AUDIO_PCM_FRAMES, at the 44.1 kHz output
#define OUT_RATE        44100
#define SEEK_SECONDS    5
#define POLL_MS         250

static bool quiet;
static bool in_raw;
static struct termios saved_tty;

static void restore_tty(void)
{
    if (in_raw) {
        tcsetattr(0, TCSANOW, &saved_tty);
        in_raw = false;
    }
}

// Keys arrive one by one: no line editing, no echo. ISIG is off too: Ctrl-C is
// then a plain byte (a quit key), so play always gets to restore the mode (the
// SDK has no atexit, and a killed program would leave the terminal raw).
static void raw_tty(void)
{
    struct termios raw;
    if (tcgetattr(0, &saved_tty) < 0)
        return;
    raw = saved_tty;
    raw.c_lflag &= ~(ICANON | ECHO | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(0, TCSANOW, &raw) == 0) {
        in_raw = true;
    }
}

static const char *open_error(int err)
{
    switch (err) {
    case EINVAL: return "not an audio file";
    case ENOTSUP: return "unsupported format";
    default: return strerror(err);
    }
}

// The line "1:02 / 3:25 [paused]", redrawn in place.
static void draw(uint32_t pos, const af_info_t *info, bool paused)
{
    char a[16], b[16];
    play_fmt_time(a, sizeof a, pos, info->rate);
    play_fmt_time(b, sizeof b, info->frames, info->rate);
    printf("\r%s / %s%s", a, b, paused ? " [paused]" : "         ");
    fflush(stdout);
}

enum { FILE_DONE, FILE_NEXT, FILE_QUIT, FILE_ERROR, FILE_NOAUDIO };

static int play_file(const char *path)
{
    af_info_t info;
    af_t *w = af_open(path, &info);
    if (!w) {
        fprintf(stderr, "play: %s: %s\n", path, open_error(errno));
        return FILE_ERROR;
    }
    if (!quiet) {
        char line[96];
        play_fmt_info(line, sizeof line, &info);
        printf("%s: %s\n", path, line);
    }

    int fd = ace_pcm_open(info.rate, 16, info.channels);
    if (fd < 0) {
        int err = errno;
        fprintf(stderr, "play: %s: %s\n", path,
                err == EBUSY ? "audio busy" : err == ENODEV ? "no audio" : strerror(err));
        af_close(w);
        return err == ENODEV ? FILE_NOAUDIO : FILE_ERROR;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);

    bool tty = isatty(0);
    bool show = !quiet && isatty(1);
    int16_t buf[CHUNK_FRAMES * 2];
    size_t have = 0, off = 0;       // frames in buf, and how many are written
    uint32_t fed = 0;               // input frames handed to the pcm fd
    uint32_t ring = (uint32_t)((uint64_t)RING_FRAMES * info.rate / OUT_RATE);
    bool eof = false, paused = false;
    int key_state = 0, result = FILE_DONE;
    uint32_t drawn = UINT32_MAX;
    size_t frame_bytes = (size_t)info.channels * 2;

    for (;;) {
        uint32_t pos = fed > ring ? fed - ring : 0;
        if (show && (pos / info.rate != drawn || drawn == UINT32_MAX)) {
            drawn = pos / info.rate;
            draw(pos, &info, paused);
        }
        if (eof && off == have)
            break;

        struct pollfd p[2];
        int n = 0;
        p[n].fd = fd;
        p[n].events = paused ? 0 : POLLOUT;
        p[n].revents = 0;
        n++;
        if (tty) {
            p[n].fd = 0;
            p[n].events = POLLIN;
            p[n].revents = 0;
            n++;
        }
        if (poll(p, n, POLL_MS) < 0) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "play: poll: %s\n", strerror(errno));
            result = FILE_ERROR;
            break;
        }

        if (tty && (p[1].revents & POLLIN)) {
            unsigned char c;
            if (read(0, &c, 1) == 1) {
                int k = play_key_feed(&key_state, c);
                if (k == PLAY_KEY_QUIT) { result = FILE_QUIT; break; }
                if (k == PLAY_KEY_NEXT) { result = FILE_NEXT; break; }
                if (k == PLAY_KEY_PAUSE) {
                    paused = !paused;
                    drawn = UINT32_MAX;
                }
                if (k == PLAY_KEY_LEFT || k == PLAY_KEY_RIGHT) {
                    uint32_t cur = fed > ring ? fed - ring : 0;
                    int delta = k == PLAY_KEY_LEFT ? -SEEK_SECONDS : SEEK_SECONDS;
                    uint32_t to = play_seek_target(cur, delta, info.rate, info.frames);
                    if (af_seek(w, to) == 0) {
                        // The ring still plays its old ~0.19 s (accepted).
                        have = off = 0;
                        fed = to + ring;
                        eof = false;
                        drawn = UINT32_MAX;
                    }
                }
            }
        }

        if (!paused && (p[0].revents & POLLOUT)) {
            if (off == have && !eof) {
                long got = af_read(w, buf, CHUNK_FRAMES);
                if (got < 0) {
                    fprintf(stderr, "play: %s: %s\n", path, strerror(errno));
                    result = FILE_ERROR;
                    break;
                }
                have = (size_t)got;
                off = 0;
                if (got == 0)
                    eof = true;
            }
            if (off < have) {
                ssize_t wr = write(fd, (char *)buf + off * frame_bytes, (have - off) * frame_bytes);
                if (wr > 0) {
                    off += (size_t)wr / frame_bytes;
                    fed += (uint32_t)((size_t)wr / frame_bytes);
                } else if (wr < 0 && errno != EAGAIN && errno != EINTR) {
                    fprintf(stderr, "play: %s: %s\n", path, strerror(errno));
                    result = FILE_ERROR;
                    break;
                }
            }
        }
    }

    close(fd);      // the tail drains on its own
    af_close(w);
    if (show)
        printf("\n");
    return result;
}

int main(int argc, char **argv)
{
    int i = 1;
    if (i < argc && !strcmp(argv[i], "-q")) {
        quiet = true;
        i++;
    }
    if (i >= argc || argv[i][0] == '-') {
        fprintf(stderr, "usage: play [-q] file...\n");
        return 2;
    }

    int status = 0;
    if (isatty(0))
        raw_tty();
    for (; i < argc; i++) {
        int r = play_file(argv[i]);
        if (r == FILE_ERROR || r == FILE_NOAUDIO)
            status = 1;
        if (r == FILE_NOAUDIO || r == FILE_QUIT)
            break;
    }
    restore_tty();
    return status;
}
