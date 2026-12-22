// usenet_conf: the newsreader's settings (17.20c). The [usenet] keys of system.conf, the
// password file $HOME/.usenet-password and the signature file $HOME/.usenet-signature.
// No UI, no network. `host:port` parsing is mail_hostport (programs/wm/mail/mail_conf.h).
#ifndef USENET_CONF_H
#define USENET_CONF_H

#include <stddef.h>

#define USENET_DEFAULT_SERVER "news.eternal-september.org:563"
#define USENET_DEFAULT_PORT 563
#define USENET_DEFAULT_MAJOR "comp humanities misc news rec sci soc talk alt"
#define USENET_PASS_MAX 128
#define USENET_SIG_MAX 2048
#define USENET_PAGE_MIN 10
#define USENET_PAGE_MAX 1000

typedef struct {
    char server[128];           // host[:port]
    char user[128];             // "": no login
    char name[96];              // the From's name
    char email[128];            // the From's address
    int page;                   // articles per load
    char major[256];            // hierarchies Subscribe lists first; "": none. Not saved
} usenet_conf_t;

// Fills *c from the [usenet] keys with a default for each one missing (a page that is not a
// number from USENET_PAGE_MIN to USENET_PAGE_MAX gives 200 and a line on stderr).
void usenet_conf_load(usenet_conf_t *c);

// True when no server has been saved yet: the first run.
int usenet_conf_is_new(void);

// Writes the keys Options edits (not major: that would freeze the default into system.conf).
// 0, or -1 with errno.
int usenet_conf_save(const usenet_conf_t *c);

// 0, or -1 with a sentence in why naming the field.
int usenet_conf_check(const usenet_conf_t *c, char *why, size_t n);

// The password: the first line of the file, "" when there is none. 0, or -1 with errno.
int usenet_password_load(char *out, size_t n);
// Through a temp file and rename, mode 0600 where the file system has modes.
int usenet_password_save(const char *pass);

// The signature, whole, cut at n-1 bytes ("" when there is none).
int usenet_signature_load(char *out, size_t n);
int usenet_signature_save(const char *text);

#endif
