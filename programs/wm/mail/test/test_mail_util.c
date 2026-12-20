// Host test for mail_folders.c (the folder tree) and mail_date.c (INTERNALDATE).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mail_date.h"
#include "mail_folders.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void add(imap_folder_t *v, size_t *n, const char *name, char delim, unsigned attrs)
{
    imap_folder_t *f = &v[(*n)++];
    memset(f, 0, sizeof *f);
    snprintf(f->name, sizeof f->name, "%s", name);
    snprintf(f->raw, sizeof f->raw, "%s", name);
    f->delim = delim;
    f->attrs = attrs;
}

static const char *show(const fnode_t *t, size_t n, size_t i)
{
    static char buf[300];
    if (i >= n)
        return "(none)";
    snprintf(buf, sizeof buf, "%d:%s", t[i].depth, t[i].name);
    return buf;
}

static void test_gmail(void)
{
    imap_folder_t f[16];
    size_t n = 0;
    add(f, &n, "[Gmail]/Trash", '/', IMAP_L_TRASH);
    add(f, &n, "Work", '/', 0);
    add(f, &n, "[Gmail]/All Mail", '/', IMAP_L_ALL);
    add(f, &n, "INBOX", '/', 0);
    add(f, &n, "[Gmail]", '/', IMAP_L_NOSELECT);
    add(f, &n, "[Gmail]/Sent Mail", '/', IMAP_L_SENT);
    add(f, &n, "[Gmail]/Drafts", '/', IMAP_L_DRAFTS);
    add(f, &n, "[Gmail]/Spam", '/', IMAP_L_JUNK);
    add(f, &n, "alpha", '/', 0);
    fnode_t *t;
    size_t nt;
    CHECK(folders_tree(f, n, &t, &nt) == 0);
    CHECK(nt == n);
    CHECK(strcmp(show(t, nt, 0), "0:INBOX") == 0);
    CHECK(strcmp(show(t, nt, 1), "0:[Gmail]") == 0);     // '[' sorts before letters
    CHECK(strcmp(show(t, nt, 2), "1:Drafts") == 0);
    CHECK(strcmp(show(t, nt, 3), "1:Sent Mail") == 0);
    CHECK(strcmp(show(t, nt, 4), "1:All Mail") == 0);
    CHECK(strcmp(show(t, nt, 5), "1:Trash") == 0);
    CHECK(strcmp(show(t, nt, 6), "1:Spam") == 0);
    CHECK(strcmp(show(t, nt, 7), "0:alpha") == 0);
    CHECK(strcmp(show(t, nt, 8), "0:Work") == 0);
    CHECK(t[0].folder == 3 && t[1].folder == 4);
    free(t);
}

static void test_dovecot(void)
{
    // Names under INBOX. with '.' as the delimiter; the parent "Archive" is not listed.
    imap_folder_t f[8];
    size_t n = 0;
    add(f, &n, "INBOX.Trash", '.', 0);
    add(f, &n, "INBOX", '.', 0);
    add(f, &n, "Archive.2025", '.', 0);
    add(f, &n, "Archive.2024", '.', 0);
    add(f, &n, "INBOX.Sent", '.', 0);
    fnode_t *t;
    size_t nt;
    CHECK(folders_tree(f, n, &t, &nt) == 0);
    CHECK(nt == 6);                                  // + the unlisted parent "Archive"
    CHECK(strcmp(show(t, nt, 0), "0:INBOX") == 0 && t[0].folder == 1);
    CHECK(strcmp(show(t, nt, 1), "1:Sent") == 0);    // by name: no special-use flags
    CHECK(strcmp(show(t, nt, 2), "1:Trash") == 0);
    CHECK(strcmp(show(t, nt, 3), "0:Archive") == 0 && t[3].folder == -1);
    CHECK(strcmp(show(t, nt, 4), "1:2024") == 0);
    CHECK(strcmp(show(t, nt, 5), "1:2025") == 0);
    free(t);
}

static void test_flat_and_empty(void)
{
    fnode_t *t;
    size_t nt;
    CHECK(folders_tree(NULL, 0, &t, &nt) == 0 && nt == 0);
    free(t);
    imap_folder_t f[3];
    size_t n = 0;
    add(f, &n, "b", '\0', 0);
    add(f, &n, "A", '\0', 0);
    add(f, &n, "inbox", '\0', 0);
    CHECK(folders_tree(f, n, &t, &nt) == 0 && nt == 3);
    CHECK(strcmp(show(t, nt, 0), "0:inbox") == 0 && strcmp(show(t, nt, 1), "0:A") == 0);
    free(t);
}

static void test_date(void)
{
    CHECK(mail_parse_internaldate("02-Jan-1970 00:00:00 +0000") == 86400);
    CHECK(mail_parse_internaldate("17-Jul-1996 02:44:25 -0700") == 837596665);
    CHECK(mail_parse_internaldate(" 5-Mar-2026 10:00:00 +0130") == 1772699400);
    CHECK(mail_parse_internaldate("02-Jan-1970 01:00:00 +0100") == 86400);
    CHECK(mail_parse_internaldate("garbage") == 0);
    CHECK(mail_parse_internaldate("") == 0);
    CHECK(mail_parse_internaldate("32-Jan-2026 00:00:00 +0000") == 0);
    CHECK(mail_parse_internaldate("01-Foo-2026 00:00:00 +0000") == 0);
}

static void test_roles(void)
{
    imap_folder_t v[12];
    size_t n = 0;
    // Gmail: special-use attributes.
    add(v, &n, "INBOX", '/', 0);
    add(v, &n, "[Gmail]", '/', IMAP_L_NOSELECT);
    add(v, &n, "[Gmail]/All Mail", '/', IMAP_L_ALL);
    add(v, &n, "[Gmail]/Trash", '/', IMAP_L_TRASH);
    add(v, &n, "[Gmail]/Drafts", '/', IMAP_L_DRAFTS);
    add(v, &n, "[Gmail]/Sent Mail", '/', IMAP_L_SENT);
    CHECK(folders_find_role(v, n, FR_TRASH) == 3);
    CHECK(folders_find_role(v, n, FR_ARCHIVE) == 2);
    CHECK(folders_find_role(v, n, FR_DRAFTS) == 4);
    CHECK(folders_find_role(v, n, FR_SENT) == 5);
    // \Archive wins over \All.
    add(v, &n, "Old", '/', IMAP_L_ARCHIVE);
    CHECK(folders_find_role(v, n, FR_ARCHIVE) == 6);

    // Dovecot-like names, no attributes.
    n = 0;
    add(v, &n, "INBOX", '.', 0);
    add(v, &n, "INBOX.Sent", '.', 0);
    add(v, &n, "INBOX.trash", '.', 0);
    add(v, &n, "INBOX.Drafts", '.', 0);
    CHECK(folders_find_role(v, n, FR_TRASH) == 2);
    CHECK(folders_find_role(v, n, FR_DRAFTS) == 3);
    CHECK(folders_find_role(v, n, FR_SENT) == 1);
    CHECK(folders_find_role(v, n, FR_ARCHIVE) == -1);

    // Nothing special; a \Noselect "Trash" is no trash.
    n = 0;
    add(v, &n, "INBOX", '/', 0);
    add(v, &n, "Trash", '/', IMAP_L_NOSELECT);
    add(v, &n, "Stuff", '/', 0);
    CHECK(folders_find_role(v, n, FR_TRASH) == -1);
    CHECK(folders_find_role(v, 0, FR_SENT) == -1);
    CHECK(folders_find_role(v, n, (folder_role_t)9) == -1);
}

int main(void)
{
    test_gmail();
    test_dovecot();
    test_flat_and_empty();
    test_date();
    test_roles();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
