// Host unit tests for a process's environment list. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "proc_env.h"

static void test_empty(void)
{
    char **env = NULL;
    assert(proc_env_get(env, "PATH") == NULL);
    assert(proc_env_unset(&env, "PATH") == 0);
    char **copy = (char **)1;
    assert(proc_env_copy(env, &copy) == 0 && copy == NULL);
    proc_env_free(env);
    char **seen = proc_env_for_program(env);
    assert(seen != NULL && seen[0] == NULL);
}

static void test_set_get_replace(void)
{
    char **env = NULL;
    assert(proc_env_set(&env, "PATH", "/sys", false) == 0);
    assert(strcmp(proc_env_get(env, "PATH"), "/sys") == 0);
    assert(proc_env_set(&env, "PATH", "/sd", false) == 0);   // kept: no overwrite
    assert(strcmp(proc_env_get(env, "PATH"), "/sys") == 0);
    assert(proc_env_set(&env, "PATH", "/sd", true) == 0);
    assert(strcmp(proc_env_get(env, "PATH"), "/sd") == 0);
    assert(proc_env_set(&env, "PA", "x", true) == 0);         // a prefix is another name
    assert(strcmp(proc_env_get(env, "PATH"), "/sd") == 0);
    assert(strcmp(proc_env_get(env, "PA"), "x") == 0);
    assert(proc_env_get(env, "P") == NULL);
    assert(proc_env_set(&env, "EMPTY", "", true) == 0);       // set, but empty
    assert(strcmp(proc_env_get(env, "EMPTY"), "") == 0);
    assert(strcmp(env[0], "PATH=/sd") == 0 && strcmp(env[1], "PA=x") == 0);
    assert(env[3] == NULL);
    proc_env_free(env);
}

static void test_bad_names(void)
{
    char **env = NULL;
    assert(proc_env_set(&env, "", "x", true) == -EINVAL);
    assert(proc_env_set(&env, "A=B", "x", true) == -EINVAL);
    assert(proc_env_set(&env, NULL, "x", true) == -EINVAL);
    assert(proc_env_set(&env, "A", NULL, true) == -EINVAL);
    assert(proc_env_unset(&env, "A=B") == -EINVAL);
    assert(proc_env_put(&env, "NOEQUALS") == -EINVAL);
    assert(proc_env_put(&env, "=x") == -EINVAL);
    assert(proc_env_get(env, "A=B") == NULL);
    assert(env == NULL);
}

static void test_put_copies(void)
{
    char **env = NULL;
    char text[] = "HOME=/sd";
    assert(proc_env_put(&env, text) == 0);
    text[5] = 'X';   // the list kept its own copy
    assert(strcmp(proc_env_get(env, "HOME"), "/sd") == 0);
    assert(proc_env_put(&env, "HOME=a=b") == 0);   // only the first '=' splits
    assert(strcmp(proc_env_get(env, "HOME"), "a=b") == 0);
    proc_env_free(env);
}

static void test_unset_keeps_order(void)
{
    char **env = NULL;
    proc_env_set(&env, "A", "1", true);
    proc_env_set(&env, "B", "2", true);
    proc_env_set(&env, "C", "3", true);
    assert(proc_env_unset(&env, "B") == 0);
    assert(strcmp(env[0], "A=1") == 0 && strcmp(env[1], "C=3") == 0 && env[2] == NULL);
    assert(proc_env_unset(&env, "C") == 0);
    assert(proc_env_unset(&env, "A") == 0);
    assert(env[0] == NULL);
    assert(proc_env_set(&env, "D", "4", true) == 0);   // grows again after emptying
    assert(strcmp(proc_env_get(env, "D"), "4") == 0);
    proc_env_free(env);
}

static void test_copy_is_independent(void)
{
    char **env = NULL;
    proc_env_set(&env, "A", "1", true);
    char **copy;
    assert(proc_env_copy(env, &copy) == 0);
    proc_env_set(&copy, "A", "2", true);
    assert(strcmp(proc_env_get(env, "A"), "1") == 0);
    assert(strcmp(proc_env_get(copy, "A"), "2") == 0);
    proc_env_free(env);
    proc_env_free(copy);
}

int main(void)
{
    test_empty();
    test_set_get_replace();
    test_bad_names();
    test_put_copies();
    test_unset_keeps_order();
    test_copy_is_independent();
    printf("proc_env: all tests passed\n");
    return 0;
}
