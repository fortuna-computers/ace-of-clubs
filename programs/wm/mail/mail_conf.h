// mail_conf: the mail client's settings (17.4c1). The [mail] keys of system.conf (a table of
// key, kind and default), the password file $HOME/.mail-password and the signature file
// $HOME/.mail-signature. No UI, no network.
#ifndef MAIL_CONF_H
#define MAIL_CONF_H

#include <stdbool.h>
#include <stddef.h>

#define MAIL_IMAP_DEFAULT "imap.gmail.com:993"
#define MAIL_SMTP_DEFAULT "smtp.gmail.com:465"
#define MAIL_IMAP_PORT 993
#define MAIL_SMTP_PORT 465
#define MAIL_PASS_MAX 128
#define MAIL_SIG_MAX 2048

typedef struct {
    char imap[128];             // host[:port]
    char smtp[128];
    char user[128];
    char name[96];
    int check;                  // minutes between checks, 0: never
    int page;                   // messages per load
    bool html;                  // prefer the HTML part
    bool remote_images;
    bool mark_read;             // mark a message read when it is opened
    bool sent_copy;             // APPEND to Sent after sending
    bool confirm_delete;
} mail_conf_t;

// Fills *c from the [mail] keys, a default for each one that is missing. A number that is
// not one, or out of its range, gives the default and a line on stderr naming the key.
void mail_conf_load(mail_conf_t *c);

// Writes every key. 0, or -1 with errno (what ace_config_set says).
int mail_conf_save(const mail_conf_t *c);

// Checks the values a dialog collected. 0, or -1 with a sentence in why naming the field.
int mail_conf_check(const mail_conf_t *c, char *why, size_t n);

// "host" or "host:port" into host (n bytes) and *port (def_port when none). 0, or -1
// (EINVAL: empty host, a port that is not 1-65535, a host too long).
int mail_hostport(const char *hp, int def_port, char *host, size_t n, int *port);

// The password: the first line of the file, "" when there is no file. 0, or -1 with errno
// for a file that exists and can't be read.
int mail_password_load(char *out, size_t n);
// Writes the file through a temp file and rename, mode 0600 when the file system has modes.
int mail_password_save(const char *pass);

// The signature, read whole into out ("" when there is no file), cut at n-1 bytes.
int mail_signature_load(char *out, size_t n);
int mail_signature_save(const char *text);

#endif
