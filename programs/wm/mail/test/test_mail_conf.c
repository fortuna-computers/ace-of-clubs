// Host test for mail_conf.c: the [mail] keys over an in-memory config, the password and
// signature files in a temp HOME, host:port parsing and the dialog's checks.
#include <ace/config.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mail_conf.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A fake of the kernel's config: a few key = value pairs.
static struct { char key[40], val[160]; } store[32];
static int nstore;

int ace_config_get(const char *section, const char *key, const char *dflt, char *buf, size_t size)
{
    (void)section;
    for (int i = 0; i < nstore; i++)
        if (strcmp(store[i].key, key) == 0) {
            snprintf(buf, size, "%s", store[i].val);
            return 0;
        }
    snprintf(buf, size, "%s", dflt != NULL ? dflt : "");
    return 0;
}

int ace_config_set(const char *section, const char *key, const char *value)
{
    (void)section;
    for (int i = 0; i < nstore; i++)
        if (strcmp(store[i].key, key) == 0) {
            snprintf(store[i].val, sizeof store[i].val, "%s", value);
            return 0;
        }
    snprintf(store[nstore].key, sizeof store[0].key, "%s", key);
    snprintf(store[nstore++].val, sizeof store[0].val, "%s", value);
    return 0;
}

static void test_defaults(void)
{
    mail_conf_t c;
    mail_conf_load(&c);
    CHECK(strcmp(c.imap, "imap.gmail.com:993") == 0);
    CHECK(strcmp(c.smtp, "smtp.gmail.com:465") == 0);
    CHECK(c.user[0] == '\0' && c.name[0] == '\0');
    CHECK(c.check == 5 && c.page == 50);
    CHECK(c.html && !c.remote_images && c.mark_read && !c.sent_copy && c.confirm_delete);
}

static void test_bad_numbers(void)
{
    ace_config_set("mail", "check", "soon");
    ace_config_set("mail", "page", "5000");
    mail_conf_t c;
    mail_conf_load(&c);                 // two lines on stderr
    CHECK(c.check == 5);
    CHECK(c.page == 50);
    ace_config_set("mail", "check", "0");
    ace_config_set("mail", "page", "25");
    mail_conf_load(&c);
    CHECK(c.check == 0 && c.page == 25);
}

static void test_roundtrip(void)
{
    mail_conf_t c;
    mail_conf_load(&c);
    snprintf(c.user, sizeof c.user, "me@example.com");
    snprintf(c.name, sizeof c.name, "Me Myself");
    c.html = false;
    c.sent_copy = true;
    c.check = 15;
    CHECK(mail_conf_save(&c) == 0);
    mail_conf_t d;
    mail_conf_load(&d);
    CHECK(strcmp(d.user, "me@example.com") == 0 && strcmp(d.name, "Me Myself") == 0);
    CHECK(!d.html && d.sent_copy && d.check == 15 && d.mark_read);
}

static void test_hostport(void)
{
    char h[64];
    int p;
    CHECK(mail_hostport("imap.example.com", 993, h, sizeof h, &p) == 0 && p == 993 && strcmp(h, "imap.example.com") == 0);
    CHECK(mail_hostport("mx.example.com:143", 993, h, sizeof h, &p) == 0 && p == 143 && strcmp(h, "mx.example.com") == 0);
    CHECK(mail_hostport("", 993, h, sizeof h, &p) < 0 && errno == EINVAL);
    CHECK(mail_hostport(":993", 993, h, sizeof h, &p) < 0);
    CHECK(mail_hostport("a:0", 993, h, sizeof h, &p) < 0);
    CHECK(mail_hostport("a:70000", 993, h, sizeof h, &p) < 0);
    CHECK(mail_hostport("a:x", 993, h, sizeof h, &p) < 0);
    CHECK(mail_hostport("averyveryverylonghostname.example.com", 993, h, 10, &p) < 0);
}

static void test_check(void)
{
    nstore = 0;
    mail_conf_t c;
    mail_conf_load(&c);
    char why[160];
    CHECK(mail_conf_check(&c, why, sizeof why) < 0 && strstr(why, "user") != NULL);
    snprintf(c.user, sizeof c.user, "me@example.com");
    CHECK(mail_conf_check(&c, why, sizeof why) == 0);
    snprintf(c.smtp, sizeof c.smtp, "smtp.example.com:99999");
    CHECK(mail_conf_check(&c, why, sizeof why) < 0 && strstr(why, "SMTP") != NULL);
    snprintf(c.smtp, sizeof c.smtp, "smtp.example.com");
    c.page = 3;
    CHECK(mail_conf_check(&c, why, sizeof why) < 0 && strstr(why, "Messages per load") != NULL);
    c.page = 50;
    c.check = -1;
    CHECK(mail_conf_check(&c, why, sizeof why) < 0 && strstr(why, "minutes") != NULL);
}

static void test_files(void)
{
    char dir[] = "/tmp/mailconfXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    setenv("HOME", dir, 1);
    char pass[MAIL_PASS_MAX], sig[MAIL_SIG_MAX];
    CHECK(mail_password_load(pass, sizeof pass) == 0 && pass[0] == '\0');   // no file
    CHECK(mail_signature_load(sig, sizeof sig) == 0 && sig[0] == '\0');
    CHECK(mail_password_save("abcd efgh") == 0);
    CHECK(mail_password_load(pass, sizeof pass) == 0 && strcmp(pass, "abcd efgh") == 0);
    char path[200];
    snprintf(path, sizeof path, "%s/.mail-password", dir);
    struct stat st;
    CHECK(stat(path, &st) == 0 && (st.st_mode & 077) == 0);
    CHECK(mail_signature_save("Me\nhttp://example.com\n") == 0);
    CHECK(mail_signature_load(sig, sizeof sig) == 0 && strcmp(sig, "Me\nhttp://example.com\n") == 0);
    CHECK(mail_signature_load(sig, 5) == 0 && strcmp(sig, "Me\nh") == 0);   // cut
    CHECK(mail_password_save("second") == 0);                                // replaced
    CHECK(mail_password_load(pass, sizeof pass) == 0 && strcmp(pass, "second") == 0);
    snprintf(path, sizeof path, "%s/.mail-password.tmp", dir);
    CHECK(access(path, F_OK) != 0);                                          // no temp file left
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

int main(void)
{
    test_defaults();
    test_bad_numbers();
    test_roundtrip();
    test_hostport();
    test_check();
    test_files();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
