// C library functions a program gets in a form that fits this OS, where
// newlib's own would act on the whole chip or on state all processes share.
// The ones with nothing behind them yet fail the way the C standard allows.
#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <string.h>

#include "esp_log.h"
#include "proc_env.h"
#include "proc_own.h"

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

// No command processor: system(NULL) says so with 0.
int proc_system(const char *command)
{
    if (command == NULL)
        return 0;
    errno = ENOSYS;
    return -1;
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
        *rec->environ_var = rec->env;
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

// No /tmp to put temporary files in.
FILE *proc_tmpfile(void)
{
    errno = ENOSYS;
    return NULL;
}

char *proc_tmpnam(char *s)
{
    (void)s;
    return NULL;
}
