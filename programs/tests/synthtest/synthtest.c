// synthtest: checks the synthesizer calls of <ace/audio.h> (task 11.3b2):
// bad arguments, the handle rules, priorities and stealing, and notes that
// end by themselves. Prints one line per failed check and a summary.
// Modes (the first three are for tests that need a second process or a ear):
//   synthtest child H   releases the handle H of another process: exit 0 if EPERM
//   synthtest hold      plays 4 notes that never end, prints their handles, exits
//   synthtest play      a slide from 880 to 220 Hz, then a chord (by ear)
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

// The call fails with the given errno.
#define FAILS(call, err) CHECK((call) == -1 && errno == (err))

static const ace_adsr_t quiet = { 1, 0, 1, 100 };   // short, held until released

static void sleep_ms(int ms)
{
    usleep((useconds_t)ms * 1000);
}

static void test_arguments(void)
{
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &quiet, 19, 0), EINVAL);
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &quiet, 20001, 0), EINVAL);
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &quiet, 440, 101), EINVAL);
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &quiet, 440, -1), EINVAL);
    FAILS(ace_synth_play(ACE_SYNTH_LOW, 4, &quiet, 440, 0), EINVAL);
    FAILS(ace_synth_play(2, ACE_SYNTH_SQUARE, &quiet, 440, 0), EINVAL);
    ace_adsr_t bad = quiet;
    bad.attack_ms = ACE_SYNTH_TIME_MAX + 1;
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &bad, 440, 0), EINVAL);
    bad = quiet;
    bad.sustain = 101;
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &bad, 440, 0), EINVAL);
    FAILS(ace_synth_set(3, 440, 0), EINVAL);
    FAILS(ace_synth_release(-1), EINVAL);
}

static void test_lifecycle(void)
{
    const ace_adsr_t slow = { 1, 0, 400, 100 };   // a release long enough to act in even if this task is held up for a while
    int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SINE, &slow, 440, 1);   // level 1: nearly silent (0 would end the release at once)
    CHECK(h >= 16);
    // A note released before the mixer has run a block is still at envelope 0 and
    // ends at once (nothing was audible), so let the attack finish first.
    sleep_ms(20);
    CHECK(ace_synth_set(h, 880, 1) == 0);
    CHECK(ace_synth_release(h) == 0);
    FAILS(ace_synth_release(h), ESTALE);
    CHECK(ace_synth_set(h, 440, 1) == 0);   // still allowed while it releases
    sleep_ms(500);
    FAILS(ace_synth_set(h, 440, 0), ESTALE);   // ended
    int d = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_NOISE, NULL, 440, 0);   // default envelope
    CHECK(d >= 16 && d != h);
    CHECK(ace_synth_release(d) == 0);
    sleep_ms(100);
}

static void test_full(void)
{
    int h[ACE_SYNTH_CHANNELS];
    int ok = 1;
    for (int i = 0; i < ACE_SYNTH_CHANNELS; i++) {
        h[i] = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_TRIANGLE, &quiet, 440, 0);
        if (h[i] < 16)
            ok = 0;
    }
    CHECK(ok);
    FAILS(ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &quiet, 440, 0), EBUSY);
    int high = ace_synth_play(ACE_SYNTH_HIGH, ACE_SYNTH_SQUARE, &quiet, 440, 0);
    CHECK(high >= 16);
    FAILS(ace_synth_release(h[0]), ESTALE);   // the oldest LOW was stolen
    CHECK(ace_synth_release(h[1]) == 0);
    for (int i = 1; i < ACE_SYNTH_CHANNELS; i++)
        ace_synth_release(h[i]);
    ace_synth_release(high);
    sleep_ms(100);
}

static void test_ends_alone(void)
{
    ace_adsr_t blip = { 1, 5, 1, 0 };   // sustain 0: free after the decay
    int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &blip, 440, 0);
    CHECK(h >= 16);
    sleep_ms(100);
    FAILS(ace_synth_release(h), ESTALE);
}

static void test_other_process(void)
{
    int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &quiet, 440, 0);
    CHECK(h >= 16);
    char cmd[64];
    snprintf(cmd, sizeof cmd, "/sys/tests/synthtest child %d", h);
    CHECK(system(cmd) == 0);
    CHECK(ace_synth_release(h) == 0);   // still ours
    sleep_ms(100);
}

static int child(const char *arg)
{
    int h = atoi(arg);
    if (ace_synth_release(h) == -1 && errno == EPERM)
        return 0;
    fprintf(stderr, "FAIL child: expected EPERM, errno %d\n", errno);
    return 1;
}

static int hold(void)
{
    const ace_adsr_t env = { 5, 0, 50, 100 };
    for (int i = 0; i < 4; i++) {
        int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_TRIANGLE, &env, 220 + 110 * i, 5);
        printf("handle %d\n", h);
    }
    return 0;   // the kernel releases them as the process ends
}

static int play(void)
{
    const ace_adsr_t env = { 10, 0, 200, 100 };
    int h = ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SQUARE, &env, 880, 40);
    if (h < 0) {
        perror("ace_synth_play");
        return 1;
    }
    for (int hz = 880; hz >= 220; hz -= 5) {
        ace_synth_set(h, (uint32_t)hz, 40);
        sleep_ms(10);
    }
    ace_synth_release(h);
    sleep_ms(300);
    static const int chord[3] = { 262, 330, 392 };
    for (int i = 0; i < 3; i++)
        ace_synth_play(ACE_SYNTH_LOW, ACE_SYNTH_SINE, &env, (uint32_t)chord[i], 30);
    sleep_ms(1000);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "child") == 0)
        return child(argv[2]);
    if (argc == 2 && strcmp(argv[1], "hold") == 0)
        return hold();
    if (argc == 2 && strcmp(argv[1], "play") == 0)
        return play();
    if (argc != 1) {
        fprintf(stderr, "usage: synthtest [child H | hold | play]\n");
        return 2;
    }
    test_arguments();
    test_lifecycle();
    test_full();
    test_ends_alone();
    test_other_process();
    printf("synthtest: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
