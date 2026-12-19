// C library functions a program gets in a form that fits this OS, where
// newlib's own would act on the whole chip or on state all processes share.
// The ones with nothing behind them yet fail the way the C standard allows.
#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "clock.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "proc_env.h"
#include "proc_own.h"
#include "proc_thread.h"

static const char *TAG = "proc";

// ESP-IDF's abort() halts the chip; a program's ends just that program.
void proc_abort(void)
{
    proc_rec_t *rec = proc_lock_self();
    if (rec != NULL)
        ESP_LOGE(TAG, "%d %s called abort()", rec->info.pid, rec->info.name);
    proc_unlock();
    proc_exit(PROC_EXIT_ABORTED);
}

// No signals yet: Ctrl-C ends the foreground program (exit 130) whatever
// handler it asks for.
void (*proc_signal(int sig, void (*handler)(int)))(int)
{
    (void)sig;
    (void)handler;
    errno = ENOSYS;
    return SIG_ERR;
}

// newlib's locale is global, so a program could change it for everyone.
// Only "C" is offered; asking for it (or for the default, "") is fine.
char *proc_setlocale(int category, const char *locale)
{
    (void)category;
    if (locale == NULL || locale[0] == '\0' || strcmp(locale, "C") == 0)
        return "C";
    return NULL;
}

// The environment: the calling process's own list (proc_env.h), copied
// from its parent's at spawn. The program's environ variable is kept
// pointing at it. getenv's result stays valid until that name changes.
char *proc_getenv(const char *name)
{
    proc_rec_t *rec = proc_lock_self();
    const char *value = rec != NULL ? proc_env_get(rec->env, name) : NULL;
    proc_unlock();
    return (char *)value;
}

// Apply a change (err from proc_env_*) the C library's way.
static int env_changed(proc_rec_t *rec, int err)
{
    if (rec != NULL && rec->environ_var != NULL)
        *rec->environ_var = proc_env_for_program(rec->env);
    proc_unlock();
    if (rec == NULL)
        ESP_LOGE(TAG, "a kernel task called a program's environment function");
    if (err != 0) {
        errno = -err;
        return -1;
    }
    return 0;
}

int proc_setenv(const char *name, const char *value, int overwrite)
{
    proc_rec_t *rec = proc_lock_self();
    int err = rec != NULL ? proc_env_set(&rec->env, name, value, overwrite != 0) : -ESRCH;
    return env_changed(rec, err);
}

int proc_unsetenv(const char *name)
{
    proc_rec_t *rec = proc_lock_self();
    int err = rec != NULL ? proc_env_unset(&rec->env, name) : -ESRCH;
    return env_changed(rec, err);
}

// Unlike POSIX, the string is copied: the list must not point into the
// program's memory, which it may free.
int proc_putenv(char *string)
{
    proc_rec_t *rec = proc_lock_self();
    int err = rec != NULL ? proc_env_put(&rec->env, string) : -ESRCH;
    return env_changed(rec, err);
}

// Programs set the system clock and the real-time clock chip together, as
// kshell's date does. EIO: only the system clock took it (lost at
// power-off). Only CLOCK_REALTIME; microseconds and below are dropped.
int proc_clock_settime(clockid_t id, const struct timespec *ts)
{
    if (id != CLOCK_REALTIME || ts == NULL) {
        errno = EINVAL;
        return -1;
    }
    esp_err_t err = clock_set(ts->tv_sec);
    if (err == ESP_OK)
        return 0;
    errno = err == ESP_ERR_INVALID_ARG ? EINVAL : EIO;
    return -1;
}

// What programs size their buffers by. ARG_MAX: spawn copies the arguments
// into memory with no fixed limit; xargs and find -exec build command lines
// this long. OPEN_MAX: the fd table.
long proc_sysconf(int name)
{
    switch (name) {
    case _SC_ARG_MAX:
        return PROC_ARG_MAX;
    case _SC_OPEN_MAX:
        return PROC_FILES_MAX;
    default:
        errno = EINVAL;
        return -1;
    }
}

// newlib's sleep is one long task delay, which a kill can't cut short (it
// would wait for the force-stop). These wait in steps, looking for a kill
// between them (proc_io_check ends the process there).
#define SLEEP_STEP_US 100000

// ESP-IDF's usleep busy-waits a time under one tick (10 ms): the thread spins
// its core at program priority, starving the other threads there (16.63: the
// game's audio thread idling in 5 ms sleeps halved a game's frame rate). So
// every step is at least a tick, a real task delay: a sleep may last longer
// than asked (POSIX allows it), never spin.
#define SLEEP_TICK_US ((uint32_t)portTICK_PERIOD_MS * 1000)

static void killable_sleep(uint64_t us)
{
    while (us > 0) {
        uint32_t step = us < SLEEP_STEP_US ? (uint32_t)us : SLEEP_STEP_US;
        if (step < SLEEP_TICK_US)
            step = SLEEP_TICK_US;
        usleep(step);
        us -= step < us ? step : us;
        proc_io_check();
    }
}

// clock() divides the run-time counter by this, so it must count microseconds.
#if !CONFIG_FREERTOS_RUN_TIME_STATS_USING_ESP_TIMER
#error "clock() needs FreeRTOS run-time stats in microseconds (esp_timer)"
#endif

// The processor time the calling process has used, as the C standard
// says: its threads' FreeRTOS run-time counters, so time spent waiting
// (sleep, input) doesn't count. newlib's would count from boot for every
// process alike.
clock_t proc_clock(void)
{
    // FreeRTOS adds to a task's counter only when the task is switched out,
    // and a busy loop alone on its core may not be for a long time. A yield
    // brings the calling thread's counter up to now (or lets another task
    // run first); other busy threads are behind by up to a tick.
    taskYIELD();
    return (clock_t)(proc_cpu_time_us() / (1000000 / CLOCKS_PER_SEC));
}

unsigned proc_sleep(unsigned seconds)
{
    killable_sleep((uint64_t)seconds * 1000000);
    return 0;
}

int proc_usleep(useconds_t us)
{
    killable_sleep(us);
    return 0;
}

// nanosleep: usleep's way, with the sleeper killable. An interrupt never
// leaves time over, so *remaining is always 0 (LuaSocket's socket.sleep).
int proc_nanosleep(const struct timespec *request, struct timespec *remaining)
{
    if (request == NULL || request->tv_sec < 0 || request->tv_nsec < 0 || request->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    killable_sleep((uint64_t)request->tv_sec * 1000000 + ((uint64_t)request->tv_nsec + 999) / 1000);
    if (remaining != NULL)
        remaining->tv_sec = remaining->tv_nsec = 0;
    return 0;
}

// getentropy (POSIX 2024): the hardware RNG. True random while Wi-Fi or
// Bluetooth runs (the radio feeds it); otherwise seeded once at boot.
// ESP-IDF's own getentropy fails a long request with EIO; POSIX says EINVAL.
#define GETENTROPY_MAX 256

int proc_getentropy(void *buf, size_t len)
{
    if (len > GETENTROPY_MAX) {
        errno = EINVAL;
        return -1;
    }
    if (len == 0)
        return 0;
    if (buf == NULL) {
        errno = EFAULT;
        return -1;
    }
    esp_fill_random(buf, len);
    return 0;
}

// newlib's perror writes to ESP-IDF's fd 2, not to the process's stderr
// stream, so its message was lost.
void proc_perror(const char *s)
{
    const char *message = strerror(errno);
    if (s != NULL && *s != '\0')
        fprintf(stderr, "%s: %s\n", s, message);
    else
        fprintf(stderr, "%s\n", message);
}

// No /tmp to put temporary files in.
char *proc_tmpnam(char *s)
{
    (void)s;
    return NULL;
}
