// config: show and change the system's settings (<ace/config.h>).
//   config                         every setting, and where it comes from
//   config get section.key         its value; exit 1 when it isn't set
//   config set section.key value   set it in /sd/etc/system.conf
//   config unset section.key       remove it there (the built-in counts again)
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <ace/config.h>

static int usage(void)
{
    fputs("usage: config\n"
          "       config get section.key\n"
          "       config set section.key value\n"
          "       config unset section.key\n", stderr);
    return 2;
}

// Split "section.key" into its two names. False (and a message) if it
// isn't that shape; the names themselves are checked by the calls.
static bool split(const char *arg, char section[ACE_CONFIG_NAME_MAX + 1],
                  char key[ACE_CONFIG_NAME_MAX + 1])
{
    const char *dot = strchr(arg, '.');
    size_t len = dot != NULL ? (size_t)(dot - arg) : 0;
    if (dot == NULL || len > ACE_CONFIG_NAME_MAX
        || strlen(dot + 1) > ACE_CONFIG_NAME_MAX) {
        fprintf(stderr, "config: %s: not section.key\n", arg);
        return false;
    }
    memcpy(section, arg, len);
    section[len] = '\0';
    strcpy(key, dot + 1);
    return true;
}

static int fail(const char *what, const char *arg)
{
    fprintf(stderr, "config: %s %s: %s\n", what, arg, strerror(errno));
    return 1;
}

static int list(void)
{
    ace_config_entry_t e;
    for (int i = 0; ace_config_entry(i, &e) == 0; i++)
        printf("%-4s%s.%s = %s\n", e.from_sd ? "sd" : "rom", e.section, e.key, e.value);
    if (errno != ENOENT) {
        fprintf(stderr, "config: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}

static int get(const char *arg)
{
    char section[ACE_CONFIG_NAME_MAX + 1], key[ACE_CONFIG_NAME_MAX + 1];
    if (!split(arg, section, key))
        return 2;
    int has = ace_config_has(section, key);
    if (has < 0)
        return fail("get", arg);
    if (has == 0)
        return 1;
    char value[ACE_CONFIG_VALUE_MAX + 1];
    if (ace_config_get(section, key, NULL, value, sizeof value) != 0)
        return fail("get", arg);
    puts(value);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1)
        return list();
    const char *cmd = argv[1];
    char section[ACE_CONFIG_NAME_MAX + 1], key[ACE_CONFIG_NAME_MAX + 1];
    if (strcmp(cmd, "get") == 0 && argc == 3)
        return get(argv[2]);
    if (strcmp(cmd, "set") == 0 && argc == 4) {
        if (!split(argv[2], section, key))
            return 2;
        return ace_config_set(section, key, argv[3]) == 0 ? 0 : fail("set", argv[2]);
    }
    if (strcmp(cmd, "unset") == 0 && argc == 3) {
        if (!split(argv[2], section, key))
            return 2;
        return ace_config_unset(section, key) == 0 ? 0 : fail("unset", argv[2]);
    }
    return usage();
}
