// A process's environment: a NULL-terminated list of "NAME=value" strings,
// each malloc'd on its own, in a malloc'd array (the layout of C's
// environ). Plain C with no FreeRTOS, so it runs in host tests; the proc
// module keeps one list per record and copies the parent's at spawn.
//
// NULL is a valid, empty list. Errors are negative errno values.
#pragma once

#include <stdbool.h>

// A copy of env (NULL for an empty one gives NULL). Returns 0 and the copy
// in *out, or -ENOMEM.
int proc_env_copy(char *const *env, char ***out);

// Free a list and its strings.
void proc_env_free(char **env);

// The value of name, or NULL when it is not set.
const char *proc_env_get(char *const *env, const char *name);

// Set name to value; when name is set already, only if overwrite.
// Returns 0, -EINVAL (name NULL, empty or containing '='; value NULL) or
// -ENOMEM (the list is unchanged).
int proc_env_set(char ***env, const char *name, const char *value, bool overwrite);

// Set from a "NAME=value" string, copied. Returns 0, -EINVAL (no '=' or an
// empty name) or -ENOMEM.
int proc_env_put(char ***env, const char *string);

// Remove name, if set. Returns 0, or -EINVAL for a bad name (as set).
int proc_env_unset(char ***env, const char *name);

// env as a program's environ sees it: an empty list is a list holding only
// the NULL end, never NULL itself (C code walks environ without a check).
char **proc_env_for_program(char **env);
