// Host test for sshd_keys.c.
#include <stdio.h>
#include <string.h>

#include "sshd_keys.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// string "ssh-ed25519" + string pk, pk = 0, 1, ... 31
#define B64 "AAAAC3NzaC1lZDI1NTE5AAAAIAABAgMEBQYHCAkKCwwNDg8QERITFBUWFxgZGhscHR4f"
static const uint8_t blob[51] = { 0, 0, 0, 11, 's', 's', 'h', '-', 'e', 'd', '2', '5', '5', '1', '9', 0, 0, 0, 32,
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
    29, 30, 31 };

static int find(const char *t, char *c, size_t cap, int *skipped)
{
    return ak_find(t, strlen(t), blob, sizeof blob, c, cap, skipped);
}

int main(void)
{
    char c[32];
    int sk;

    CHECK(find("ssh-ed25519 " B64 " andre@pc\n", c, sizeof c, &sk) == 1);
    CHECK(strcmp(c, "andre@pc") == 0 && sk == 0);
    CHECK(find("ssh-ed25519 " B64 "\n", c, sizeof c, &sk) == 1 && c[0] == '\0');
    CHECK(find("ssh-ed25519 " B64 " a comment with spaces\n", c, sizeof c, NULL) == 1);
    CHECK(strcmp(c, "a comment with spaces") == 0);
    CHECK(find("ssh-ed25519 " B64 " long comment here\n", c, 5, NULL) == 1 && strcmp(c, "long") == 0);
    CHECK(find("ssh-ed25519 " B64, NULL, 0, NULL) == 1);   // no newline, no comment buffer

    // not in the file
    CHECK(find("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA x\n", c, sizeof c, NULL) == 0);
    CHECK(find("", c, sizeof c, &sk) == 0 && sk == 0);
    CHECK(find("\n\n  \n# only a comment\n", c, sizeof c, &sk) == 0 && sk == 0);

    // other lines are skipped; the key further down is found
    CHECK(find("ssh-rsa AAAAB3NzaC1yc2E= old\n# note\nssh-ed25519 " B64 " second\n", c, sizeof c, &sk) == 1);
    CHECK(strcmp(c, "second") == 0 && sk == 0);
    CHECK(find("ssh-ed25519 !!notbase64!! x\nssh-ed25519 " B64 " ok\n", c, sizeof c, NULL) == 1 && strcmp(c, "ok") == 0);

    // option lines are skipped and counted, even when they hold the key
    CHECK(find("command=\"ls\" ssh-ed25519 " B64 " x\nfrom=\"1.2.3.4\",no-pty ssh-ed25519 " B64 "\n", c, sizeof c, &sk) == 0);
    CHECK(sk == 2);

    // CRLF, indentation, trailing blanks
    CHECK(find("  ssh-ed25519\t" B64 "  pc  \r\n", c, sizeof c, NULL) == 1 && strcmp(c, "pc") == 0);

    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
