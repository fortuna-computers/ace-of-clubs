// The ssh program's command line (task 8.12c): pure, host-tested.
//   ssh [-p port] [-l user] [user@]host [command...]
#pragma once
#include <stddef.h>

#define SSH_ARGS_USER_MAX 64
#define SSH_ARGS_HOST_MAX 256
#define SSH_ARGS_CMD_MAX  1024

typedef struct {
    char host[SSH_ARGS_HOST_MAX];
    int port;
    char user[SSH_ARGS_USER_MAX];
    char command[SSH_ARGS_CMD_MAX];   // the words after the host, joined with spaces
    int has_command;
} ssh_args_t;

// conf_user: the config key ssh.user ("" or NULL when unset). 0 on success;
// -1 with err holding the whole message to print (usage text included, ends
// in a newline).
int ssh_args_parse(int argc, char **argv, const char *conf_user, ssh_args_t *a, char *err, size_t err_size);
