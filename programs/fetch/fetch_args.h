// fetch's command line, parsed without I/O (task 8.5). Host-tested.
#pragma once

#define FETCH_MAX_HEADERS 32
#define FETCH_MAX_DATA    16

typedef struct {
    int fail;               // -f
    int include;            // -i
    int head;               // -I
    int silent;             // -s
    int verbose;            // -v
    int follow;             // -L
    int remote_name;        // -O
    int insecure;           // -k: no certificate check (https)
    const char *cacert;     // --cacert FILE: CAs to trust instead of the built-in ones
    const char *out_file;   // -o, or NULL
    const char *method;     // -X, or NULL
    const char *url;
    const char *headers[FETCH_MAX_HEADERS];   // -H, each "Name: value"
    int nheaders;
    const char *data[FETCH_MAX_DATA];         // -d; "@file" and "@-" kept as typed
    int ndata;
} fetch_args_t;

// 0 and *a filled in, or -1 (the caller prints the usage and exits 2).
int fetch_parse_args(int argc, char **argv, fetch_args_t *a);

#define FETCH_USAGE "usage: fetch [-fiIksvL] [-o file | -O] [-d data] [-X method] [-H header]...\n" \
                    "             [--cacert file] url\n"
