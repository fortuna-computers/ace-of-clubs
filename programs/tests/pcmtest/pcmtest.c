// pcmtest: checks ace_pcm_open (task 11.3c2): bad arguments, the two-stream
// limit, read and lseek refused, blocking writes paced by the mixer, odd write
// sizes, O_NONBLOCK, poll, and a slot freeing after close. Prints one line per
// failed check and a summary.
//   pcmtest tone   plays 2 s of 440 Hz at 44100 Hz stereo (by ear)
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ace/audio.h>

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

#define FAILS(call, err) CHECK((call) == -1 && errno == (err))

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

// A quiet 440 Hz square wave, 16-bit mono at 22050 Hz: 50 samples a period.
static void square(int16_t *out, int n)
{
    for (int i = 0; i < n; i++)
        out[i] = (i % 50) < 25 ? 3000 : -3000;
}

// Writes bytes bytes in pieces; returns the wall time in ms.
static long write_timed(int fd, const void *buf, size_t bytes, size_t piece)
{
    long start = now_ms();
    for (size_t off = 0; off < bytes; off += piece) {
        size_t n = bytes - off < piece ? bytes - off : piece;
        if (write(fd, (const char *)buf + off, n) != (ssize_t)n)
            break;
    }
    return now_ms() - start;
}

// Waits until a stream can be opened again (a closed one drains first).
static int open_when_free(uint32_t rate, int bits, int ch, int ms)
{
    long end = now_ms() + ms;
    for (;;) {
        int fd = ace_pcm_open(rate, bits, ch);
        if (fd >= 0 || errno != EBUSY || now_ms() > end)
            return fd;
        usleep(10000);
    }
}

static void test_arguments(void)
{
    FAILS(ace_pcm_open(7999, 16, 1), EINVAL);
    FAILS(ace_pcm_open(48001, 16, 1), EINVAL);
    FAILS(ace_pcm_open(22050, 12, 1), EINVAL);
    FAILS(ace_pcm_open(22050, 16, 0), EINVAL);
    FAILS(ace_pcm_open(22050, 16, 3), EINVAL);
}

static void test_limits(void)
{
    int a = ace_pcm_open(22050, 16, 1);
    int b = ace_pcm_open(8000, 8, 2);
    CHECK(a >= 0 && b >= 0);
    FAILS(ace_pcm_open(22050, 16, 1), EBUSY);
    char c;
    FAILS(read(a, &c, 1), EBADF);
    FAILS(lseek(a, 0, SEEK_SET), ESPIPE);
    CHECK((fcntl(a, F_GETFL) & O_ACCMODE) == O_WRONLY);
    close(a);
    close(b);
    int again = open_when_free(22050, 16, 1, 300);   // the drain frees a slot
    CHECK(again >= 0);
    int again2 = open_when_free(22050, 16, 1, 300);
    CHECK(again2 >= 0);
    close(again);
    close(again2);
}

static void test_blocking(void)
{
    int fd = open_when_free(22050, 16, 1, 300);
    CHECK(fd >= 0);
    if (fd < 0)
        return;
    int16_t buf[500];
    square(buf, 500);
    // 1 s of audio = 22050 samples = 44100 bytes, in 1000-byte pieces.
    static int16_t second[22050];
    square(second, 22050);
    long ms = write_timed(fd, second, sizeof second, 1000);
    CHECK(ms >= 700 && ms <= 1100);
    if (ms < 700 || ms > 1100)
        fprintf(stderr, "blocking write took %ld ms\n", ms);
    // Odd sizes return their length.
    CHECK(write(fd, buf, 1) == 1);
    CHECK(write(fd, buf + 1, 3) == 3);
    CHECK(write(fd, buf, 0) == 0);
    close(fd);
}

static void test_nonblock_and_poll(void)
{
    int fd = open_when_free(22050, 16, 1, 300);
    CHECK(fd >= 0);
    if (fd < 0)
        return;
    struct pollfd p = { .fd = fd, .events = POLLOUT };
    CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLOUT));
    CHECK(fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) == 0);
    CHECK((fcntl(fd, F_GETFL) & O_NONBLOCK) != 0);
    static int16_t big[16384];   // more than the ring holds at 22050 Hz mono
    square(big, 16384);
    ssize_t n = write(fd, big, sizeof big);
    CHECK(n > 0 && n < (ssize_t)sizeof big);
    FAILS(write(fd, big, sizeof big), EAGAIN);
    p.revents = 0;
    CHECK(poll(&p, 1, 0) == 0);          // full: not writable
    p.revents = 0;
    CHECK(poll(&p, 1, 200) == 1 && (p.revents & POLLOUT));   // the mixer drains it
    close(fd);
}

static void tone(void)
{
    int fd = ace_pcm_open(44100, 16, 2);
    if (fd < 0) {
        perror("pcmtest: ace_pcm_open");
        return;
    }
    static int16_t buf[4410 * 2];   // 100 ms of stereo frames
    for (int i = 0; i < 4410; i++) {
        int16_t v = (i % 100) < 50 ? 4000 : -4000;   // 441 Hz
        buf[2 * i] = buf[2 * i + 1] = v;
    }
    for (int i = 0; i < 20; i++)
        write(fd, buf, sizeof buf);
    close(fd);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "tone") == 0) {
        tone();
        return 0;
    }
    if (argc != 1) {
        fprintf(stderr, "usage: pcmtest [tone]\n");
        return 2;
    }
    test_arguments();
    test_limits();
    test_blocking();
    test_nonblock_and_poll();
    printf("pcmtest: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
