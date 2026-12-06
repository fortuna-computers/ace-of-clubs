#include "proc_env.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

// strdup is not in C11 (host tests build with -std=c11).
static char *copy_string(const char *s)
{
    size_t size = strlen(s) + 1;
    char *copy = malloc(size);
    if (copy != NULL)
        memcpy(copy, s, size);
    return copy;
}

static size_t count(char *const *env)
{
    size_t n = 0;
    while (env != NULL && env[n] != NULL)
        n++;
    return n;
}

static bool valid_name(const char *name, size_t len)
{
    return name != NULL && len > 0 && memchr(name, '=', len) == NULL;
}

// The index of the entry for name (len bytes), or -1.
static long find(char *const *env, const char *name, size_t len)
{
    for (size_t i = 0; env != NULL && env[i] != NULL; i++)
        if (strncmp(env[i], name, len) == 0 && env[i][len] == '=')
            return (long)i;
    return -1;
}

int proc_env_copy(char *const *env, char ***out)
{
    size_t n = count(env);
    if (n == 0) {
        *out = NULL;
        return 0;
    }
    char **copy = calloc(n + 1, sizeof *copy);
    if (copy == NULL)
        return -ENOMEM;
    for (size_t i = 0; i < n; i++) {
        copy[i] = copy_string(env[i]);
        if (copy[i] == NULL) {
            proc_env_free(copy);
            return -ENOMEM;
        }
    }
    *out = copy;
    return 0;
}

void proc_env_free(char **env)
{
    for (size_t i = 0; env != NULL && env[i] != NULL; i++)
        free(env[i]);
    free(env);
}

const char *proc_env_get(char *const *env, const char *name)
{
    if (name == NULL)
        return NULL;
    size_t len = strlen(name);
    long i = valid_name(name, len) ? find(env, name, len) : -1;
    return i >= 0 ? env[i] + len + 1 : NULL;
}

// Put entry (malloc'd "NAME=value", name len bytes) in the list, replacing
// the old entry for its name. Takes entry over, also on failure.
static int install(char ***env, char *entry, size_t len)
{
    long i = find(*env, entry, len);
    if (i >= 0) {
        free((*env)[i]);
        (*env)[i] = entry;
        return 0;
    }
    size_t n = count(*env);
    char **grown = realloc(*env, (n + 2) * sizeof *grown);
    if (grown == NULL) {
        free(entry);
        return -ENOMEM;
    }
    grown[n] = entry;
    grown[n + 1] = NULL;
    *env = grown;
    return 0;
}

int proc_env_set(char ***env, const char *name, const char *value, bool overwrite)
{
    size_t len = name != NULL ? strlen(name) : 0;
    if (!valid_name(name, len) || value == NULL)
        return -EINVAL;
    if (!overwrite && find(*env, name, len) >= 0)
        return 0;
    size_t value_len = strlen(value);
    char *entry = malloc(len + 1 + value_len + 1);
    if (entry == NULL)
        return -ENOMEM;
    memcpy(entry, name, len);
    entry[len] = '=';
    memcpy(entry + len + 1, value, value_len + 1);
    return install(env, entry, len);
}

int proc_env_put(char ***env, const char *string)
{
    const char *eq = string != NULL ? strchr(string, '=') : NULL;
    if (eq == NULL || eq == string)
        return -EINVAL;
    char *entry = copy_string(string);
    if (entry == NULL)
        return -ENOMEM;
    return install(env, entry, (size_t)(eq - string));
}

int proc_env_unset(char ***env, const char *name)
{
    size_t len = name != NULL ? strlen(name) : 0;
    if (!valid_name(name, len))
        return -EINVAL;
    long i = find(*env, name, len);
    if (i < 0)
        return 0;
    free((*env)[i]);
    size_t n = count(*env);
    memmove(&(*env)[i], &(*env)[i + 1], (n - (size_t)i) * sizeof **env);   // NULL included
    return 0;
}

char **proc_env_for_program(char **env)
{
    static char *empty[] = { NULL };
    return env != NULL ? env : empty;
}
