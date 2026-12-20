// Settings and helpers shared by our network servers (telnetd, httpd): one password and one
// LAN filter, read from the `[remote]` config section. Task 8.6b1.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define REMOTE_PASSWORD_MAX 64

// addr: the peer's IPv4 address in host order. allow_any: 1 for `remote.allow = any`.
// Under `lan` only 127/8, 10/8, 172.16/12, 192.168/16 and 169.254/16 pass.
int remote_allowed(uint32_t addr, int allow_any);

// Equal strings, in time that depends on the longer length only.
int remote_secure_equal(const char *a, size_t alen, const char *b, size_t blen);

// "1".."65535" -> 0 and *port; anything else -> -1.
int remote_parse_port(const char *s, int *port);

typedef struct {
    char password[REMOTE_PASSWORD_MAX + 1];
    int allow_any;
    int port;
} remote_conf_t;

// Reads remote.password, remote.allow and PROG.port (default_port if unset). On a bad or
// missing setting prints the error on stderr, prefixed "PROG: ", and returns -1.
int remote_conf_load(const char *prog, int default_port, remote_conf_t *c);
// The same, except that an unset remote.password is no error: c->password stays empty (sshd
// takes key logins without one). Task 14.12c.
int remote_conf_load_opt(const char *prog, int default_port, remote_conf_t *c);
