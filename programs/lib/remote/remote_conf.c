// Reads the [remote] settings (task 8.6b1); see remote.h. Board-tested through telnetd.t.
#include "remote.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <ace/config.h>

static int load(const char *prog, int default_port, remote_conf_t *c, int need_password)
{
    char buf[32];
    memset(c, 0, sizeof *c);
    if (ace_config_get("remote", "password", "", c->password, sizeof c->password) != 0) {
        if (errno == ERANGE)
            fprintf(stderr, "%s: remote.password is longer than %d characters\n", prog, REMOTE_PASSWORD_MAX);
        else
            fprintf(stderr, "%s: remote.password: %s\n", prog, strerror(errno));
        return -1;
    }
    if (need_password && c->password[0] == '\0') {
        fprintf(stderr, "%s: no password set (config set remote.password ...)\n", prog);
        return -1;
    }
    ace_config_get("remote", "allow", "lan", buf, sizeof buf);
    if (strcmp(buf, "any") == 0) {
        c->allow_any = 1;
    } else if (strcmp(buf, "lan") != 0) {
        fprintf(stderr, "%s: remote.allow: '%s' is not lan or any\n", prog, buf);
        return -1;
    }
    c->port = default_port;
    if (ace_config_has(prog, "port")) {
        ace_config_get(prog, "port", "", buf, sizeof buf);
        if (remote_parse_port(buf, &c->port) != 0) {
            fprintf(stderr, "%s: %s.port: '%s' is not a port\n", prog, prog, buf);
            return -1;
        }
    }
    return 0;
}

int remote_conf_load(const char *prog, int default_port, remote_conf_t *c)
{
    return load(prog, default_port, c, 1);
}

int remote_conf_load_opt(const char *prog, int default_port, remote_conf_t *c)
{
    return load(prog, default_port, c, 0);
}
