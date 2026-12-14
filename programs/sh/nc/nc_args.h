// nc's command line, parsed without I/O (task 8.4). Host-tested.
#pragma once

typedef struct {
    int listen;          // -l
    int udp;             // -u
    int verbose;         // -v
    int scan;            // -z
    int family;          // 0 any, 4 or 6
    int timeout;         // -w seconds, 0 = none
    const char *host;    // NULL when listening
    int port_lo, port_hi;
} nc_args_t;

// 0 and *a filled in, or -1 (the caller prints the usage).
int nc_parse_args(int argc, char **argv, nc_args_t *a);

#define NC_USAGE "usage: nc [-46uvz] [-w secs] host port[-port]\n" \
                 "       nc -l [-46uv] [-w secs] port\n"
